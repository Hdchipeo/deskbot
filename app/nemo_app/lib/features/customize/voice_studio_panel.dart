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
  String? _presetId, _override, _notice, _readError;
  ({int version, String? presetId})? _savedAwaitingRead;
  bool _wakeGreeting = false;
  bool _presetEdited = false, _overrideEdited = false, _wakeGreetingEdited = false;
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

  bool get _dirty => _presetEdited || _overrideEdited || _wakeGreetingEdited;
  bool get _canEdit => !_busy && _savedAwaitingRead == null;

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
    _wakeGreeting = config.wakeGreetingEnabled;
    _presetEdited = _overrideEdited = _wakeGreetingEdited = false;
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
      final awaiting = _savedAwaitingRead;
      if (awaiting != null &&
          previous?.epoch == config.epoch &&
          config.version < awaiting.version) {
        return;
      }
      setState(() {
        _accessLost = false;
        _readError = null;
        _config = config;
        _catalog = presets;
        _savedAwaitingRead = null;
        if (previous != null && config.epoch != previous.epoch) {
          _resetDraft(config);
          _clearAudio();
          _notice = 'Quyền sở hữu đã thay đổi. Đã tải lại cấu hình.';
        } else if (!_dirty) {
          _resetDraft(config);
        } else {
          if (!_presetEdited) _presetId = config.presetId;
          if (!_overrideEdited) _override = config.override;
          if (!_wakeGreetingEdited) _wakeGreeting = config.wakeGreetingEnabled;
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
          _notice = null;
          _savedAwaitingRead = null;
          _clearAudio();
          _config = null;
          _catalog = [];
          _presetId = _override = null;
          _wakeGreeting = false;
          _presetEdited = _overrideEdited = _wakeGreetingEdited = false;
          _editVersion = null;
        }
        _readError = status == 404
            ? 'Máy chủ này chưa hỗ trợ Giọng của Nemo.'
            : _error(status);
      });
    } catch (_) {
      if (mounted) setState(() => _readError = _error(null));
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
    final editVersion = _editVersion;
    if (!_canEdit || !_dirty || _config == null || editVersion == null) return;
    final config = _config!;
    final patch = <String, dynamic>{
      'expected_config_version': editVersion,
      if (_presetEdited) 'sound_preset_id': _presetId,
      if (_presetEdited && config.pinnedRevision != null)
        'pinned_revision': null,
      if (_overrideEdited) 'dsp_override': _override,
      if (_wakeGreetingEdited) 'wake_greeting_enabled': _wakeGreeting,
    };
    final savedPreset =
        _presetEdited ? _presetId : config.desired['preset_id'] as String?;
    setState(() {
      _busy = true;
      _notice = null;
    });
    try {
      await widget.api.save(widget.deviceId, patch, _scope);
      if (!mounted) return;
      setState(() {
        _presetEdited = _overrideEdited = _wakeGreetingEdited = false;
        _savedAwaitingRead = (version: editVersion + 1, presetId: savedPreset);
      });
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
        await _play(raw ? 0 : 1);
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
      'zephyr' => 'Ấm áp và gần gũi.',
      'sadachbia' => 'Nhẹ nhàng, điềm tĩnh.',
      _ => '',
    };
  }

  String _friendlyName(VoiceStudioPreset preset) => switch (preset.id) {
        'zephyr-b' => 'Nemo Thân Thiện',
        'sadachbia-06' || 'sadachbia-bypass' => 'Nemo Điềm Tĩnh',
        _ => preset.label,
      };

  Color _accentInk(BuildContext context) =>
      Theme.of(context).brightness == Brightness.light
          ? NemoTheme.accentDeep
          : NemoTheme.accentHover;

  Widget _voices(BuildContext context, VoiceStudioConfig config) {
    final theme = Theme.of(context);
    final awaiting = _savedAwaitingRead;
    final ackStatus = config.status(online: true);
    final pending = awaiting != null || ackStatus == VoiceStudioStatus.pending;
    final desiredId =
        awaiting == null ? config.desired['preset_id'] : awaiting.presetId;
    final desired = _findPreset(
        desiredId, awaiting == null ? config.desired['revision'] : null);
    final applied = config.applied;
    final lastAck = _findPreset(applied?['preset_id'], applied?['revision']);
    final currentLabel =
        ackStatus == VoiceStudioStatus.original ? ackStatus.label : 'Đang dùng';
    final statuses = <String, String>{
      if (widget.online && desired != null && !pending)
        desired.id: currentLabel,
      if (widget.online &&
          pending &&
          lastAck != null &&
          lastAck.id != desiredId &&
          (applied?['status'] == 'applied' || applied?['status'] == 'degraded'))
        lastAck.id: 'Đã xác nhận',
      if (pending && desired != null) desired.id: 'Chờ áp dụng',
    };
    final fallback = <String>[
      if (!widget.online) 'Robot ngoại tuyến',
      if (desired == null && (pending || widget.online))
        if (desiredId == null)
          pending
              ? 'Chờ áp dụng · Giọng mặc định'
              : 'Giọng mặc định · $currentLabel'
        else
          pending
              ? 'Chờ áp dụng · Giọng đã lưu'
              : 'Giọng đã lưu · $currentLabel',
    ];
    final presets = [
      ..._catalog.where((preset) => preset.voice == 'Zephyr'),
      ..._catalog.where((preset) => preset.voice != 'Zephyr'),
    ];
    return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
      if (presets.isEmpty)
        const Padding(
          padding: EdgeInsets.symmetric(vertical: 8),
          child: Text('Chưa có giọng nào để chọn.'),
        )
      else
        Semantics(
          container: true,
          explicitChildNodes: true,
          label: 'Chọn giọng',
          child: Column(children: [
            for (final (i, preset) in presets.indexed) ...[
              if (i > 0)
                Divider(height: 1, thickness: 1, color: theme.dividerColor),
              _voiceRow(context, preset, statuses[preset.id]),
            ],
          ]),
        ),
      if (fallback.isNotEmpty)
        Padding(
          padding: const EdgeInsets.only(top: 6),
          child: Semantics(
            liveRegion: true,
            child: Text(fallback.join(' · '),
                key: const ValueKey('voice-studio-status'),
                style: theme.textTheme.bodySmall
                    ?.copyWith(color: theme.colorScheme.onSurfaceVariant)),
          ),
        ),
    ]);
  }

  Widget _voiceRow(
      BuildContext context, VoiceStudioPreset preset, String? sync) {
    final theme = Theme.of(context);
    final colors = theme.colorScheme;
    final selected = _presetEdited && preset.id == _presetId;
    final inUse =
        sync == 'Đang dùng' || sync == VoiceStudioStatus.original.label;
    final listening = _audition?.id == preset.id;
    final loading = listening && _loadingAudio;
    final ready = listening && _clips.containsKey(_raw);
    final playing = listening && _playing != null;
    final name = _friendlyName(preset);
    final description = _description(preset);
    final VoidCallback? select = !_canEdit
        ? null
        : () => setState(() {
              _clearAudio();
              _presetId = preset.id;
              _presetEdited = _presetId != _config?.presetId ||
                  _config?.pinnedRevision != null;
            });
    return Material(
      color: selected
          ? Color.alphaBlend(
              NemoTheme.accent.withValues(alpha: .075), colors.surface)
          : Colors.transparent,
      borderRadius: BorderRadius.circular(10),
      child: Row(children: [
        Expanded(
          child: Semantics(
            button: true,
            enabled: select != null,
            selected: selected,
            label: [
              name,
              if (description.isNotEmpty) description,
              if (selected) 'Đã chọn, chưa lưu',
              if (sync != null) sync
            ].join('. '),
            liveRegion: sync != null,
            onTap: select,
            excludeSemantics: true,
            child: InkWell(
              key: ValueKey('voice-preset-${preset.id}'),
              onTap: select,
              borderRadius: BorderRadius.circular(10),
              child: Container(
                constraints: const BoxConstraints(minHeight: 56),
                padding: EdgeInsets.fromLTRB(0, 8, sync == null ? 4 : 12, 8),
                child: LayoutBuilder(builder: (context, constraints) {
                  final detail = theme.textTheme.bodySmall
                      ?.copyWith(color: colors.onSurfaceVariant);
                  return Row(
                    crossAxisAlignment: CrossAxisAlignment.center,
                    children: [
                      Expanded(
                        child: Column(
                          mainAxisSize: MainAxisSize.min,
                          crossAxisAlignment: CrossAxisAlignment.start,
                          children: [
                            Text(name,
                                maxLines: 1,
                                overflow: TextOverflow.ellipsis,
                                style: theme.textTheme.titleSmall
                                    ?.copyWith(fontWeight: FontWeight.w700)),
                            Text(description.isEmpty ? '\u200b' : description,
                                maxLines: 1,
                                overflow: TextOverflow.ellipsis,
                                style: detail),
                          ],
                        ),
                      ),
                      if (selected) ...[
                        const SizedBox(width: 9),
                        Icon(Icons.check_rounded,
                            key: ValueKey('voice-row-draft-${preset.id}'),
                            size: 18,
                            color: _accentInk(context)),
                      ],
                      if (sync != null) ...[
                        const SizedBox(width: 6),
                        ConstrainedBox(
                          constraints: BoxConstraints(
                              maxWidth: constraints.maxWidth * .58),
                          child: DecoratedBox(
                            key: ValueKey('voice-row-badge-${preset.id}'),
                            decoration: BoxDecoration(
                              color: inUse
                                  ? NemoTheme.accent.withValues(alpha: .10)
                                  : Colors.transparent,
                              borderRadius: BorderRadius.circular(5),
                            ),
                            child: Padding(
                              padding: EdgeInsets.symmetric(
                                  horizontal: inUse ? 5 : 0),
                              child: Text(sync,
                                  key: ValueKey('voice-row-sync-${preset.id}'),
                                  maxLines: 1,
                                  overflow: TextOverflow.ellipsis,
                                  style: detail?.copyWith(
                                      color: sync == 'Đã xác nhận'
                                          ? null
                                          : _accentInk(context),
                                      fontWeight: FontWeight.w600)),
                            ),
                          ),
                        ),
                      ],
                    ],
                  );
                }),
              ),
            ),
          ),
        ),
        IconButton(
          key: ValueKey('voice-listen-${preset.id}'),
          tooltip: loading
              ? 'Đang tải mẫu $name'
              : !preset.hasPreview
                  ? 'Chưa có mẫu $name'
                  : playing
                      ? 'Tạm dừng $name'
                      : ready
                          ? 'Phát mẫu $name'
                          : 'Nghe thử $name',
          style: IconButton.styleFrom(
            foregroundColor: NemoTheme.accent,
            minimumSize: const Size.square(48),
            tapTargetSize: MaterialTapTargetSize.padded,
          ),
          onPressed:
              preset.hasPreview && !loading ? () => _listen(preset) : null,
          icon: loading
              ? const SizedBox.square(
                  dimension: 17,
                  child: CircularProgressIndicator(strokeWidth: 2))
              : Icon(
                  playing
                      ? Icons.pause_circle_outline_rounded
                      : Icons.play_circle_outline_rounded,
                  size: 25),
        ),
      ]),
    );
  }

  Widget _comparison(BuildContext context, VoiceStudioPreset preset) => Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          TextButton.icon(
            style: TextButton.styleFrom(
                foregroundColor: _accentInk(context),
                minimumSize: const Size(48, 48)),
            onPressed: () => setState(() => _compare = !_compare),
            icon: Icon(
                _compare
                    ? Icons.expand_less_rounded
                    : Icons.expand_more_rounded,
                size: 18),
            label: const Text('So sánh hai bản nghe'),
          ),
          if (_compare)
            Padding(
              padding: const EdgeInsets.symmetric(horizontal: 10),
              child: Semantics(
                container: true,
                label: 'So sánh ${_friendlyName(preset)}',
                child: Wrap(spacing: 8, children: [
                  ChoiceChip(
                      label: const Text('Bản gốc'),
                      selected: _raw,
                      onSelected: (_) => _changeVariant(true)),
                  ChoiceChip(
                      label: const Text('Bản Nemo'),
                      selected: !_raw,
                      onSelected: (_) => _changeVariant(false)),
                ]),
              ),
            ),
        ],
      );

  Widget _advanced(BuildContext context, VoiceStudioConfig config) =>
      ExpansionTileTheme(
        data: NemoTheme.customizeAccordion,
        child: ExpansionTile(
          minTileHeight: 48,
          title: Text('Tùy chọn giọng',
              style: TextStyle(
                  fontSize: 13.5,
                  fontWeight: FontWeight.w600,
                  color: _accentInk(context))),
          children: [
            if (config.desired['voice'] case final String voice
                when voice.isNotEmpty)
              ListTile(
                  title: const Text('Giọng kỹ thuật'), subtitle: Text(voice)),
            if (config.desired['preset_id'] case final String id)
              ListTile(title: const Text('Preset ID'), subtitle: Text(id)),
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
              value: _override == 'bypass',
              onChanged: !_canEdit
                  ? null
                  : (enabled) => setState(() {
                        _clearAudio();
                        _override = enabled ? 'bypass' : null;
                        _overrideEdited = _override != config.override;
                      }),
            ),
            ListTile(
              title: Text('Khôi phục mặc định',
                  style: TextStyle(color: _accentInk(context))),
              enabled: _canEdit,
              onTap: () => setState(() {
                _clearAudio();
                _presetId = _override = null;
                _presetEdited =
                    config.presetId != null || config.pinnedRevision != null;
                _overrideEdited = config.override != null;
              }),
            ),
            ListTile(
                title: const Text('Tải lại giọng Nemo'),
                enabled: !_busy,
                onTap: _refresh),
          ],
        ),
      );

  @override
  Widget build(BuildContext context) {
    final config = _config;
    final theme = Theme.of(context);
    final colors = theme.colorScheme;
    final notice = _notice ?? _readError;
    return Card(
      margin: EdgeInsets.zero,
      clipBehavior: Clip.antiAlias,
      child: Padding(
        padding: const EdgeInsets.all(16),
        child:
            Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
          Semantics(
              header: true,
              child: Text('Giọng của Nemo',
                  style: TextStyle(
                      fontSize: 17,
                      fontWeight: FontWeight.w700,
                      color: colors.onSurface))),
          const SizedBox(height: 4),
          if (config != null)
            _voices(context, config)
          else if (_busy && !_accessLost)
            const LinearProgressIndicator(),
          if (notice != null)
            Padding(
              padding: const EdgeInsets.only(top: 8),
              child: Semantics(
                  liveRegion: true,
                  child: Text(notice,
                      key: const ValueKey('voice-studio-notice'),
                      style: theme.textTheme.bodySmall
                          ?.copyWith(color: colors.onSurfaceVariant))),
            ),
          if (config != null) ...[
            SwitchListTile(
              key: const ValueKey('voice-wake-greeting-switch'),
              contentPadding: EdgeInsets.zero,
              title: const Text('Lời chào khi đánh thức'),
              subtitle: const Text(
                'Nemo chào ngắn khi đánh thức; nói tiếp để cắt lời ngay',
              ),
              value: _wakeGreeting,
              onChanged: !_canEdit
                  ? null
                  : (enabled) => setState(() {
                        _wakeGreeting = enabled;
                        _wakeGreetingEdited =
                            _wakeGreeting != config.wakeGreetingEnabled;
                      }),
            ),
            AnimatedSize(
              alignment: Alignment.topCenter,
              duration: MediaQuery.disableAnimationsOf(context)
                  ? Duration.zero
                  : const Duration(milliseconds: 160),
              child: _dirty
                  ? Column(
                      crossAxisAlignment: CrossAxisAlignment.stretch,
                      children: [
                          if (_overrideEdited ||
                              (_presetEdited && _presetId == null))
                            Padding(
                              padding: const EdgeInsets.only(top: 6),
                              child: Text(
                                _presetEdited && _presetId == null
                                    ? 'Chưa lưu · Giọng mặc định'
                                    : _override == 'bypass'
                                        ? 'Chưa lưu · Bản gốc'
                                        : 'Chưa lưu · Theo preset',
                                style: theme.textTheme.bodySmall
                                    ?.copyWith(color: _accentInk(context)),
                              ),
                            ),
                          const SizedBox(height: 8),
                          FilledButton(
                            onPressed: _canEdit ? _save : null,
                            style: FilledButton.styleFrom(
                                minimumSize: const Size.fromHeight(48)),
                            child: const Text('Áp dụng'),
                          ),
                        ])
                  : const SizedBox.shrink(),
            ),
            if (_audition case final preset? when !_usesOriginal(preset))
              _comparison(context, preset),
            _advanced(context, config),
          ] else if (_readError != null && !_accessLost)
            Align(
                alignment: Alignment.centerLeft,
                child: TextButton(
                    onPressed: _busy ? null : _refresh,
                    child: const Text('Tải lại giọng Nemo'))),
        ]),
      ),
    );
  }
}
