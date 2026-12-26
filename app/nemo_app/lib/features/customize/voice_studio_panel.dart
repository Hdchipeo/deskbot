import 'dart:async';
import 'dart:typed_data';

import 'package:dio/dio.dart';
import 'package:flutter/material.dart';

import '../../core/network/ws_client.dart';
import 'voice_preview_player.dart';
import 'voice_studio_api.dart';

class VoiceStudioPanel extends StatefulWidget {
  const VoiceStudioPanel(
      {super.key,
      required this.deviceId,
      required this.api,
      required this.ws,
      required this.online});

  final String deviceId;
  final VoiceStudioApi api;
  final NemoWsClient ws;
  final bool online;

  @override
  State<VoiceStudioPanel> createState() => _VoiceStudioPanelState();
}

class _VoiceStudioPanelState extends State<VoiceStudioPanel>
    with WidgetsBindingObserver {
  final _scope = CancelToken();
  final _player = VoicePreviewPlayer();
  StreamSubscription<Map<String, dynamic>>? _events;
  StreamSubscription<WsConnectionState>? _connection;
  Timer? _poll, _playback;
  CancelToken? _previewRequest;
  VoiceStudioConfig? _config;
  List<VoiceStudioPreset> _catalog = [];
  String? _presetId, _override, _notice;
  bool _presetEdited = false, _overrideEdited = false;
  bool _visible = false, _foreground = true, _busy = false, _reload = false;
  bool _accessLost = false, _loadingAudio = false;
  int? _editVersion, _playing, _paused;
  int _playGeneration = 0;
  ({Uint8List raw, Uint8List processed})? _clips;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
    _events = widget.ws.events.listen((event) {
      if (event['type'] == 'voice_config_updated' &&
          event['device_id'] == widget.deviceId &&
          event['ownership_epoch'] is int &&
          (_config == null ||
              event['ownership_epoch'] as int >= _config!.epoch)) {
        unawaited(_refresh());
      }
    });
    _connection = widget.ws.connectionStates.listen((state) {
      if (state == WsConnectionState.connected) unawaited(_refresh());
      if (state != WsConnectionState.connected) {
        _clearAudio();
        if (mounted && !_accessLost) setState(() {});
      }
    });
  }

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    final visible = TickerMode.of(context);
    if (_visible == visible) return;
    _visible = visible;
    _observe();
  }

  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    _foreground = state == AppLifecycleState.resumed;
    _observe();
  }

  void _observe() {
    _poll?.cancel();
    if (!_visible || !_foreground) {
      _clearAudio();
      return;
    }
    unawaited(_refresh());
    _poll = Timer.periodic(const Duration(seconds: 8), (_) => _refresh());
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    _scope.cancel();
    _clearAudio();
    _events?.cancel();
    _connection?.cancel();
    _poll?.cancel();
    super.dispose();
  }

  bool get _dirty => _presetEdited || _overrideEdited;

  void _clearAudio() {
    _previewRequest?.cancel();
    _loadingAudio = false;
    _clips = null;
    _stopPlayback();
  }

  void _stopPlayback() {
    ++_playGeneration;
    _playback?.cancel();
    if (_playing != null || _paused != null) unawaited(_player.stop());
    _playing = _paused = null;
  }

  void _resetDraft(VoiceStudioConfig config) {
    _presetId = config.presetId;
    _override = config.override;
    _presetEdited = _overrideEdited = false;
    _editVersion = config.version;
  }

  VoiceStudioPreset? get _previewPreset {
    final id =
        _presetId ?? (_presetEdited ? null : _config?.desired['preset_id']);
    for (final preset in _catalog) {
      if (preset.id == id) {
        final pinned = _presetEdited ? null : _config?.pinnedRevision;
        return pinned == null || pinned == preset.revision ? preset : null;
      }
    }
    return null;
  }

  Future<void> _refresh({bool fromSave = false, bool conflict = false}) async {
    if (!mounted || !_foreground || !_visible) return;
    if (_busy && !fromSave) {
      _reload = true;
      return;
    }
    if (!fromSave) setState(() => _busy = true);
    try {
      final results = await Future.wait<Object>([
        widget.api.read(widget.deviceId, _scope),
        widget.api.catalog(_scope),
      ]);
      final config = results.first as VoiceStudioConfig;
      final presets = results.last as List<VoiceStudioPreset>;
      if (!mounted) return;
      final previous = _config;
      final revision = _previewPreset?.revision;
      setState(() {
        _accessLost = false;
        _config = config;
        _catalog = presets;
        if (previous != null && config.epoch != previous.epoch) {
          _resetDraft(config);
          _clearAudio();
          _notice = 'Quyền sở hữu đã thay đổi. Đã tải lại cấu hình.';
        } else if (!_dirty) {
          _resetDraft(config);
        } else {
          if (!_presetEdited) _presetId = config.presetId;
          if (!_overrideEdited) _override = config.override;
          if (conflict) _editVersion = config.version;
        }
        if (previous?.desired['snapshot_hash'] !=
                config.desired['snapshot_hash'] ||
            revision != _previewPreset?.revision) {
          _clearAudio();
        }
        if (conflict && _dirty) {
          _notice = 'Cấu hình đã đổi ở nơi khác. Kiểm tra rồi bấm Áp dụng lại.';
        }
      });
    } on DioException catch (error) {
      if (!mounted || CancelToken.isCancel(error)) return;
      final status = error.response?.statusCode;
      setState(() {
        if (status == 401 || status == 403 || status == 404) {
          _accessLost = true;
          _clearAudio();
          _config = null;
          _catalog = [];
          _presetId = _override = null;
          _presetEdited = _overrideEdited = false;
          _editVersion = null;
        }
        _notice = status == 404
            ? 'Máy chủ này chưa hỗ trợ Giọng của Nemo.'
            : _error(status);
      });
    } catch (_) {
      if (mounted) setState(() => _notice = _error(null));
    } finally {
      if (!fromSave) _finish();
    }
  }

  void _finish() {
    if (!mounted) return;
    setState(() => _busy = false);
    if (_reload) {
      _reload = false;
      unawaited(_refresh());
    }
  }

  Future<void> _save() async {
    if (_busy || !_dirty || _config == null || _editVersion == null) return;
    final config = _config!;
    final patch = <String, dynamic>{
      'expected_config_version': _editVersion,
      if (_presetEdited) 'sound_preset_id': _presetId,
      if (_presetEdited && config.pinnedRevision != null)
        'pinned_revision': null,
      if (_overrideEdited) 'dsp_override': _override,
    };
    setState(() {
      _busy = true;
      _notice = null;
    });
    try {
      await widget.api.save(widget.deviceId, patch, _scope);
      if (!mounted) return;
      _presetEdited = _overrideEdited = false;
      _notice = 'Đã lưu. Nemo nhận cấu hình ở phiên thoại kế tiếp.';
      await _refresh(fromSave: true);
    } on DioException catch (error) {
      if (!mounted || CancelToken.isCancel(error)) return;
      if (error.response?.statusCode == 409) {
        await _refresh(fromSave: true, conflict: true);
      } else {
        setState(() => _notice = _error(error.response?.statusCode));
        if ([401, 403].contains(error.response?.statusCode)) {
          await _refresh(fromSave: true);
        }
      }
    } finally {
      _finish();
    }
  }

  String _error(int? status) => switch (status) {
        401 || 403 => 'Phiên đăng nhập hoặc quyền truy cập đã thay đổi.',
        404 => 'Chưa có mẫu nghe cho phiên bản này.',
        409 => 'Phiên bản mẫu đã đổi. Tải lại để thử lại.',
        429 => 'Đã hết hạn mức nghe thử. Hãy thử lại sau.',
        202 => 'Mẫu đang được xử lý. Hãy thử lại sau.',
        _ => 'Chưa kết nối được dịch vụ. Hãy thử lại.',
      };

  Future<void> _loadAudio() async {
    final preset = _previewPreset;
    if (preset == null || !preset.hasPreview || _loadingAudio) return;
    _clearAudio();
    final token = CancelToken();
    _previewRequest = token;
    setState(() {
      _loadingAudio = true;
      _notice = null;
    });
    try {
      final raw =
          widget.api.preview(widget.deviceId, preset, raw: true, token: token);
      final processed = preset.profile == 'bypass' || _override == 'bypass'
          ? raw
          : widget.api
              .preview(widget.deviceId, preset, raw: false, token: token);
      final samples = await Future.wait([raw, processed], eagerError: true);
      if (!mounted ||
          token.isCancelled ||
          token != _previewRequest ||
          !_foreground ||
          !_visible) return;
      setState(() => _clips = (raw: samples.first, processed: samples.last));
    } on DioException catch (error) {
      if (!mounted || token != _previewRequest || token.isCancelled) return;
      setState(() => _notice = _error(error.response?.statusCode));
      if ([401, 403, 409].contains(error.response?.statusCode))
        unawaited(_refresh());
    } finally {
      if (mounted && token == _previewRequest)
        setState(() => _loadingAudio = false);
      token.cancel();
    }
  }

  Future<void> _play(int clip) async {
    final clips = _clips;
    if (clips == null) return;
    if (_playing == clip) {
      _playback?.cancel();
      setState(() {
        _paused = clip;
        _playing = null;
      });
      await _player.setPaused(true);
      return;
    }
    final resume = _paused == clip;
    if (!resume) setState(_stopPlayback);
    final bytes = clip == 0 ? clips.raw : clips.processed;
    final generation = ++_playGeneration;
    setState(() {
      _playing = clip;
      _paused = null;
    });
    final ok =
        resume ? await _player.setPaused(false) : await _player.playWav(bytes);
    if (!mounted || generation != _playGeneration || _playing != clip) return;
    if (!ok) {
      setState(() {
        _playing = null;
        _notice = 'Không phát được mẫu. Hãy bấm phát lại.';
      });
      return;
    }
    _playback = Timer.periodic(const Duration(milliseconds: 350), (_) async {
      if (!await _player.isPlaying() &&
          mounted &&
          generation == _playGeneration &&
          _playing == clip) {
        _playback?.cancel();
        setState(() => _playing = null);
      }
    });
  }

  String _revision(Map<String, dynamic>? snapshot) =>
      snapshot?['revision'] == null ? '—' : 'r${snapshot!['revision']}';

  @override
  Widget build(BuildContext context) {
    final config = _config;
    final preset = _previewPreset;
    final expectedPresetMissing =
        _presetId != null && !_catalog.any((item) => item.id == _presetId);
    return Card(
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          Row(children: [
            const Expanded(
                child: Text('Giọng của Nemo',
                    style:
                        TextStyle(fontSize: 18, fontWeight: FontWeight.w700))),
            IconButton(
                tooltip: 'Tải lại giọng Nemo',
                onPressed: _busy ? null : () => _refresh(),
                icon: const Icon(Icons.refresh)),
          ]),
          if (_notice != null)
            Text(_notice!, key: const ValueKey('voice-studio-notice')),
          if (config == null) ...[
            if (_busy && !_accessLost) const LinearProgressIndicator(),
          ] else ...[
            Wrap(spacing: 8, runSpacing: 4, children: [
              Chip(
                  label: Text('Đã lưu (Desired) ${_revision(config.desired)}')),
              Chip(label: Text('ACK (Applied) ${_revision(config.applied)}')),
            ]),
            Text(config.state(online: widget.online),
                key: const ValueKey('voice-studio-status')),
            if (!widget.online)
              const Text(
                  'Robot đang ngoại tuyến. Bạn vẫn có thể lưu khi máy chủ truy cập được.'),
            if (config.applied?['actual_dsp'] case final String profile)
              Text(profile == 'bypass'
                  ? 'DSP theo ACK: bypass'
                  : 'DSP theo ACK: $profile'),
            const SizedBox(height: 12),
            DropdownButton<String>(
              key: const ValueKey('voice-studio-preset'),
              isExpanded: true,
              value: _presetId ?? '',
              items: [
                const DropdownMenuItem(
                    value: '', child: Text('Mặc định của hệ thống')),
                if (expectedPresetMissing)
                  DropdownMenuItem(
                      value: _presetId,
                      child: Text('Preset hiện tại ($_presetId)')),
                for (final item in _catalog)
                  DropdownMenuItem(
                      value: item.id,
                      child: Text('${item.label} · r${item.revision}',
                          overflow: TextOverflow.ellipsis)),
              ],
              onChanged: _busy
                  ? null
                  : (value) => setState(() {
                        _clearAudio();
                        _presetId = value == '' ? null : value;
                        _presetEdited = _presetId != config.presetId ||
                            config.pinnedRevision != null;
                      }),
            ),
            if (preset != null)
              Text(
                  '${preset.voice} · ${preset.language} · ${preset.profile == 'bypass' ? 'Giọng gốc (bypass)' : 'Profile DSP đã duyệt'}'),
            SwitchListTile(
                contentPadding: EdgeInsets.zero,
                title: const Text('Dùng giọng gốc (bypass DSP)'),
                value: _override == 'bypass',
                onChanged: _busy
                    ? null
                    : (enabled) => setState(() {
                          _clearAudio();
                          _override = enabled ? 'bypass' : null;
                          _overrideEdited = _override != config.override;
                        })),
            const Text('Cao độ và độ sáng dùng cấu hình của profile đã duyệt.'),
            const SizedBox(height: 8),
            if (_loadingAudio) const LinearProgressIndicator(),
            if (preset?.hasPreview == true)
              Wrap(spacing: 8, runSpacing: 4, children: [
                OutlinedButton(
                    onPressed: _loadingAudio ? null : _loadAudio,
                    child: const Text('Tải mẫu A/B')),
                for (final (index, label) in [
                  (0, 'A · Raw'),
                  (1, 'B · Processed')
                ])
                  OutlinedButton.icon(
                      onPressed: _clips == null ? null : () => _play(index),
                      icon: Icon(
                          _playing == index ? Icons.pause : Icons.play_arrow),
                      label: Text(label)),
              ])
            else
              const Text('Chưa có mẫu nghe cho phiên bản này.'),
            const SizedBox(height: 8),
            Wrap(spacing: 8, children: [
              FilledButton(
                  onPressed: _busy || !_dirty ? null : _save,
                  child: const Text('Áp dụng')),
              TextButton(
                  onPressed: _busy
                      ? null
                      : () => setState(() {
                            _clearAudio();
                            _presetId = _override = null;
                            _presetEdited = config.presetId != null ||
                                config.pinnedRevision != null;
                            _overrideEdited = config.override != null;
                          }),
                  child: const Text('Về mặc định')),
            ]),
          ],
        ]),
      ),
    );
  }
}
