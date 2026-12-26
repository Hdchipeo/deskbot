import 'dart:async';
import 'dart:typed_data';

import 'package:dio/dio.dart';
import 'package:flutter/material.dart';

import '../../core/network/ws_client.dart';
import '../../core/theme/nemo_theme.dart';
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
  final Map<bool, Uint8List> _clips = {};
  VoiceStudioPreset? _audition;
  bool _compare = false, _raw = false;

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
    _clips.clear();
    _audition = null;
    _compare = _raw = false;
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

  VoiceStudioPreset? _findPreset(Object? id, [Object? revision]) {
    for (final preset in _catalog) {
      if (preset.id == id && (revision == null || preset.revision == revision))
        return preset;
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
      final audition = _audition;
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
            (audition != null &&
                _findPreset(audition.id, audition.revision) == null)) {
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

  bool _usesOriginal(VoiceStudioPreset preset) =>
      preset.profile == 'bypass' ||
      (_override == 'bypass' &&
          preset.id == (_presetId ?? _config?.desired['preset_id']));

  Future<void> _listen(VoiceStudioPreset preset) async {
    if (_audition?.id != preset.id || _audition?.revision != preset.revision) {
      setState(() {
        _clearAudio();
        _audition = preset;
        _raw = _usesOriginal(preset);
      });
    }
    final raw = _raw;
    if (_clips.containsKey(raw)) return _play(raw ? 0 : 1);
    if (_loadingAudio) return;
    final token = CancelToken();
    _previewRequest = token;
    setState(() {
      _loadingAudio = true;
      _notice = null;
    });
    try {
      final sample = await widget.api
          .preview(widget.deviceId, preset, raw: raw, token: token);
      if (mounted &&
          !token.isCancelled &&
          token == _previewRequest &&
          _foreground &&
          _visible) {
        setState(() => _clips[raw] = sample);
      }
    } on DioException catch (error) {
      if (!mounted || token != _previewRequest || token.isCancelled) return;
      setState(() => _notice = _error(error.response?.statusCode));
      if ([401, 403, 409].contains(error.response?.statusCode)) {
        unawaited(_refresh());
      }
    } finally {
      if (mounted && token == _previewRequest) {
        setState(() => _loadingAudio = false);
      }
      token.cancel();
    }
  }

  void _changeVariant(bool raw) {
    if (raw == _raw) return;
    setState(() {
      _previewRequest?.cancel();
      _previewRequest = null;
      _loadingAudio = false;
      _stopPlayback();
      _raw = raw;
    });
  }

  Future<void> _play(int clip) async {
    final bytes = _clips[clip == 0];
    if (bytes == null) return;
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

  String _description(VoiceStudioPreset preset) {
    final text = preset.description?.trim();
    if (text?.isNotEmpty == true) return text!;
    return switch (preset.voice.toLowerCase()) {
      'zephyr' => 'Ấm áp, gần gũi cho những cuộc trò chuyện hằng ngày.',
      'sadachbia' => 'Điềm tĩnh, giữ nguyên màu giọng gốc.',
      _ => 'Một cách khác để Nemo trò chuyện cùng bạn.',
    };
  }

  String _friendlyName(VoiceStudioPreset preset) => switch (preset.id) {
        'zephyr-b' => 'Nemo Thân Thiện',
        'sadachbia-06' || 'sadachbia-bypass' => 'Nemo Điềm Tĩnh',
        _ => preset.label,
      };

  String _snapshotName(Map<String, dynamic>? snapshot) {
    final preset = _findPreset(snapshot?['preset_id'], snapshot?['revision']);
    if (preset != null) return _friendlyName(preset);
    final voice = snapshot?['voice'];
    if (voice is String && voice.isNotEmpty) return voice;
    return switch (snapshot?['preset_id']) {
      'zephyr-b' => 'Nemo Thân Thiện',
      'sadachbia-06' || 'sadachbia-bypass' => 'Nemo Điềm Tĩnh',
      null => 'Giọng mặc định',
      _ => 'Giọng đã lưu',
    };
  }

  Widget _hero(BuildContext context, VoiceStudioConfig? config) {
    final colors = Theme.of(context).colorScheme;
    final status = config?.status(online: widget.online);
    final saved = config?.desired;
    final applied = config?.applied;
    final confirmed = _findPreset(applied?['preset_id'], applied?['revision']);
    final desired = _findPreset(saved?['preset_id'], saved?['revision']);
    final shown = applied == null ? desired : confirmed;
    final title = _snapshotName(applied ?? saved);
    final heading = switch (status) {
      VoiceStudioStatus.pending when applied != null => 'Xác nhận gần nhất',
      VoiceStudioStatus.pending => 'Giọng đang chờ',
      null => null,
      _ => 'Giọng hiện tại',
    };
    final supporting = switch (status) {
      VoiceStudioStatus.applied => 'Nemo đã nhận giọng này.',
      VoiceStudioStatus.original =>
        'Nemo đang dùng bản giọng gốc của giọng này.',
      VoiceStudioStatus.pending =>
        'Nemo sẽ nhận bản đã lưu ở cuộc trò chuyện mới.',
      null => 'Chọn giọng phù hợp với cách bạn muốn Nemo trò chuyện.',
    };
    final draftPreset = _findPreset(_presetId);
    final draft = !_presetEdited
        ? _snapshotName(saved)
        : _presetId == null
            ? 'Mặc định của hệ thống'
            : draftPreset == null
                ? 'Giọng đã chọn'
                : _friendlyName(draftPreset);
    final (statusIcon, statusColor) = switch (status) {
      VoiceStudioStatus.applied => (
          Icons.check_circle_rounded,
          colors.tertiary
        ),
      VoiceStudioStatus.original => (
          Icons.graphic_eq_rounded,
          colors.onSurfaceVariant
        ),
      _ => (
          Icons.schedule_rounded,
          Theme.of(context).brightness == Brightness.light
              ? NemoTheme.accentDeep
              : colors.primary
        ),
    };

    return DecoratedBox(
      decoration: BoxDecoration(
        borderRadius: BorderRadius.circular(25),
        border: Border.all(color: colors.outlineVariant),
        gradient: LinearGradient(
          begin: Alignment.topRight,
          end: Alignment.bottomLeft,
          colors: [
            Color.alphaBlend(
                colors.primary.withValues(alpha: .10), colors.surface),
            colors.surface,
          ],
        ),
      ),
      child: Padding(
        padding: const EdgeInsets.all(20),
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          Row(children: [
            const Expanded(
                child: Text('Giọng của Nemo',
                    style:
                        TextStyle(fontSize: 16, fontWeight: FontWeight.w700))),
            IconButton(
              tooltip: 'Tải lại giọng Nemo',
              onPressed: _busy ? null : () => _refresh(),
              icon: const Icon(Icons.refresh_rounded, size: 19),
            ),
          ]),
          const SizedBox(height: 10),
          Row(crossAxisAlignment: CrossAxisAlignment.start, children: [
            SizedBox.square(
              dimension: 65,
              child: ClipRRect(
                borderRadius: BorderRadius.circular(19),
                child: Image.asset('assets/images/nemo_app_icon_1024.png',
                    fit: BoxFit.cover,
                    cacheWidth: 192,
                    excludeFromSemantics: true),
              ),
            ),
            const SizedBox(width: 15),
            Expanded(
                child: Column(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    children: [
                  if (heading != null)
                    Text(heading,
                        style: TextStyle(
                          color: colors.onSurfaceVariant,
                          fontSize: 12,
                          fontWeight: FontWeight.w600,
                        )),
                  Text(title,
                      style: const TextStyle(
                          fontSize: 25,
                          height: 1.14,
                          fontWeight: FontWeight.w700)),
                  const SizedBox(height: 6),
                  Text(shown == null ? supporting : _description(shown),
                      style: TextStyle(
                          fontSize: 14,
                          height: 1.4,
                          color: colors.onSurfaceVariant)),
                ])),
          ]),
          if (status != null) ...[
            const SizedBox(height: 18),
            Semantics(
                liveRegion: true,
                child: Wrap(
                  spacing: 7,
                  runSpacing: 3,
                  crossAxisAlignment: WrapCrossAlignment.center,
                  children: [
                    Icon(statusIcon, size: 17, color: statusColor),
                    Text(status.label,
                        key: const ValueKey('voice-studio-status'),
                        style: TextStyle(
                            color: statusColor, fontWeight: FontWeight.w700)),
                  ],
                )),
            const SizedBox(height: 5),
            Text(supporting,
                style: TextStyle(
                    fontSize: 13, height: 1.4, color: colors.onSurfaceVariant)),
          ],
          if (status == VoiceStudioStatus.pending && applied != null) ...[
            const SizedBox(height: 10),
            Text('Đang chờ: ${_snapshotName(saved)}',
                key: const ValueKey('voice-studio-pending-voice'),
                style:
                    const TextStyle(fontSize: 13, fontWeight: FontWeight.w700)),
          ],
          if (_dirty) ...[
            const SizedBox(height: 8),
            Text('Chưa lưu: $draft${_override == 'bypass' ? ' · Bản gốc' : ''}',
                key: const ValueKey('voice-studio-draft-voice'),
                style: TextStyle(fontSize: 13, color: colors.onSurfaceVariant)),
          ],
          if (config == null && _busy && !_accessLost) ...[
            const SizedBox(height: 12),
            const LinearProgressIndicator(),
          ],
        ]),
      ),
    );
  }

  Widget _voiceCard(BuildContext context, VoiceStudioPreset preset) {
    final colors = Theme.of(context).colorScheme;
    final selected = preset.id ==
        (_presetId ?? (_presetEdited ? null : _config?.desired['preset_id']));
    final listening = _audition?.id == preset.id;
    final loading = listening && _loadingAudio;
    final ready = listening && _clips.containsKey(_raw);
    final playing = listening && _playing != null;
    final playLabel = playing
        ? 'Tạm dừng'
        : ready
            ? 'Phát mẫu'
            : 'Nghe thử';
    return Material(
      color: selected
          ? Color.alphaBlend(
              colors.primary.withValues(alpha: .07), colors.surface)
          : colors.surface,
      shape: RoundedRectangleBorder(
        borderRadius: BorderRadius.circular(18),
        side: BorderSide(
            color: selected ? colors.primary : colors.outlineVariant),
      ),
      child: Padding(
        padding: const EdgeInsets.all(6),
        child: Row(children: [
          Expanded(
            child: Semantics(
                selected: selected,
                child: InkWell(
                  key: ValueKey('voice-preset-${preset.id}'),
                  borderRadius: BorderRadius.circular(13),
                  onTap: _busy
                      ? null
                      : () => setState(() {
                            _clearAudio();
                            _presetId = preset.id;
                            _presetEdited = _presetId != _config?.presetId ||
                                _config?.pinnedRevision != null;
                          }),
                  child: Padding(
                    padding: const EdgeInsets.fromLTRB(8, 9, 4, 9),
                    child: Row(children: [
                      Icon(
                          selected
                              ? Icons.check_circle_rounded
                              : Icons.graphic_eq_rounded,
                          size: 22,
                          color: selected
                              ? colors.primary
                              : colors.onSurfaceVariant),
                      const SizedBox(width: 10),
                      Expanded(
                          child: Column(
                              crossAxisAlignment: CrossAxisAlignment.start,
                              children: [
                            Text(_friendlyName(preset),
                                style: const TextStyle(
                                    fontSize: 16, fontWeight: FontWeight.w700)),
                            const SizedBox(height: 3),
                            Text(_description(preset),
                                style: TextStyle(
                                    color: colors.onSurfaceVariant,
                                    fontSize: 13,
                                    height: 1.35)),
                          ])),
                    ]),
                  ),
                )),
          ),
          IconButton(
            key: ValueKey('voice-listen-${preset.id}'),
            tooltip: loading
                ? 'Đang tải mẫu ${_friendlyName(preset)}'
                : !preset.hasPreview
                    ? 'Chưa có mẫu ${_friendlyName(preset)}'
                    : '$playLabel ${_friendlyName(preset)}',
            constraints: const BoxConstraints(minHeight: 48, minWidth: 48),
            onPressed:
                preset.hasPreview && !loading ? () => _listen(preset) : null,
            icon: loading
                ? const SizedBox.square(
                    dimension: 17,
                    child: CircularProgressIndicator(strokeWidth: 2))
                : Icon(playing
                    ? Icons.pause_rounded
                    : ready
                        ? Icons.play_arrow_rounded
                        : Icons.headphones_rounded),
          ),
        ]),
      ),
    );
  }

  Widget _compareView(BuildContext context, VoiceStudioPreset preset) {
    final colors = Theme.of(context).colorScheme;
    return DecoratedBox(
      decoration: BoxDecoration(
          color: colors.surface,
          borderRadius: BorderRadius.circular(17),
          border: Border.all(color: colors.outlineVariant)),
      child: Padding(
        padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 4),
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
          TextButton.icon(
            onPressed: () => setState(() => _compare = !_compare),
            icon: Icon(
                _compare ? Icons.expand_less_rounded : Icons.tune_rounded,
                size: 18),
            label: const Text('So sánh hai bản nghe'),
          ),
          if (_compare)
            Padding(
              padding: const EdgeInsets.fromLTRB(8, 0, 8, 10),
              child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Wrap(spacing: 8, runSpacing: 4, children: [
                      ChoiceChip(
                          label: const Text('Bản gốc'),
                          selected: _raw,
                          onSelected: (_) => _changeVariant(true)),
                      ChoiceChip(
                          label: const Text('Bản Nemo'),
                          selected: !_raw,
                          onSelected: (_) => _changeVariant(false)),
                    ]),
                    Text(
                        'Đang chọn mẫu ${_friendlyName(preset)}. Bấm biểu tượng nghe trên thẻ để tải hoặc phát.',
                        style: TextStyle(
                            fontSize: 12, color: colors.onSurfaceVariant)),
                  ]),
            ),
        ]),
      ),
    );
  }

  @override
  Widget build(BuildContext context) {
    final config = _config;
    final colors = Theme.of(context).colorScheme;
    final presets = [
      ..._catalog.where((preset) => preset.voice == 'Zephyr'),
      ..._catalog.where((preset) => preset.voice != 'Zephyr'),
    ];
    return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
      _hero(context, config),
      if (config != null) ...[
        const SizedBox(height: 22),
        if (!widget.online)
          const Padding(
            padding: EdgeInsets.only(bottom: 14),
            child: Text(
                'Robot đang ngoại tuyến. Bạn vẫn có thể lưu, Nemo sẽ nhận khi kết nối lại.'),
          ),
        const Text('Chọn giọng',
            style: TextStyle(fontSize: 18, fontWeight: FontWeight.w700)),
        const SizedBox(height: 10),
        if (presets.isEmpty)
          const Padding(
              padding: EdgeInsets.symmetric(vertical: 8),
              child: Text('Chưa có giọng nào để chọn.')),
        LayoutBuilder(builder: (context, constraints) {
          final columns = constraints.maxWidth >= 575 &&
                  MediaQuery.textScalerOf(context).scale(16) < 24
              ? 2
              : 1;
          final width = (constraints.maxWidth - (columns - 1) * 10) / columns;
          return Wrap(spacing: 10, runSpacing: 9, children: [
            for (final preset in presets)
              SizedBox(width: width, child: _voiceCard(context, preset)),
          ]);
        }),
        if (_audition case final preset? when !_usesOriginal(preset)) ...[
          const SizedBox(height: 10),
          _compareView(context, preset),
        ],
      ],
      if (_notice != null)
        Padding(
          padding: const EdgeInsets.fromLTRB(1, 14, 1, 3),
          child: Semantics(
              liveRegion: true,
              child: Text(_notice!,
                  key: const ValueKey('voice-studio-notice'),
                  style: TextStyle(color: colors.onSurfaceVariant))),
        ),
      if (config != null) ...[
        const SizedBox(height: 15),
        FilledButton(
          onPressed: _busy || !_dirty ? null : _save,
          style: FilledButton.styleFrom(minimumSize: const Size.fromHeight(50)),
          child: const Text('Áp dụng'),
        ),
        Align(
          alignment: Alignment.center,
          child: TextButton(
            onPressed: _busy
                ? null
                : () => setState(() {
                      _clearAudio();
                      _presetId = _override = null;
                      _presetEdited = config.presetId != null ||
                          config.pinnedRevision != null;
                      _overrideEdited = config.override != null;
                    }),
            child: const Text('Khôi phục mặc định'),
          ),
        ),
        ExpansionTile(
          tilePadding: const EdgeInsets.symmetric(horizontal: 3),
          title:
              const Text('Chi tiết nâng cao', style: TextStyle(fontSize: 14)),
          children: [
            if (config.desired['voice'] case final String voice
                when voice.isNotEmpty)
              ListTile(
                  title: const Text('Giọng kỹ thuật'), subtitle: Text(voice)),
            ListTile(
                title: const Text('Revision đã lưu'),
                trailing: Text(_revision(config.desired))),
            ListTile(
                title: const Text('Revision Gateway xác nhận'),
                trailing: Text(_revision(config.applied)),
                subtitle: Text(config.matchingAck
                    ? 'ACK hiện hành'
                    : 'Chưa có ACK hiện hành')),
            if (config.applied?['actual_dsp'] case final String profile)
              ListTile(
                  title: const Text('Profile theo ACK'),
                  subtitle: Text(profile)),
            SwitchListTile(
              title: const Text('Luôn dùng bản gốc'),
              subtitle: const Text('Bỏ qua xử lý giọng (bypass).'),
              value: _override == 'bypass',
              onChanged: _busy
                  ? null
                  : (enabled) => setState(() {
                        _clearAudio();
                        _override = enabled ? 'bypass' : null;
                        _overrideEdited = _override != config.override;
                      }),
            ),
          ],
        ),
      ],
    ]);
  }
}
