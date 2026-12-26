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
  ({int version, String name})? _savedAwaitingRead;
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
          _presetEdited = _overrideEdited = false;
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
    };
    final savedName = _presetEdited
        ? _snapshotName({'preset_id': _presetId})
        : _snapshotName(config.desired);
    setState(() {
      _busy = true;
      _notice = null;
    });
    try {
      await widget.api.save(widget.deviceId, patch, _scope);
      if (!mounted) return;
      setState(() {
        _presetEdited = _overrideEdited = false;
        _savedAwaitingRead = (version: editVersion + 1, name: savedName);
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

  String _snapshotName(Map<String, dynamic>? snapshot) {
    final preset = _findPreset(snapshot?['preset_id'], snapshot?['revision']);
    if (preset != null) return _friendlyName(preset);
    return switch (snapshot?['preset_id']) {
      'zephyr-b' => 'Nemo Thân Thiện',
      'sadachbia-06' || 'sadachbia-bypass' => 'Nemo Điềm Tĩnh',
      null => 'Giọng mặc định',
      _ => 'Giọng đã lưu',
    };
  }

  Color _accentInk(BuildContext context) =>
      Theme.of(context).brightness == Brightness.light
          ? NemoTheme.accentDeep
          : NemoTheme.accentHover;

  Widget _avatar(double size) => ClipRRect(
        borderRadius: BorderRadius.circular(size / 4),
        child: Image.asset('assets/images/nemo_app_icon_1024.png',
            width: size,
            height: size,
            cacheWidth: 144,
            fit: BoxFit.cover,
            excludeFromSemantics: true),
      );

  Widget _hero(BuildContext context, VoiceStudioConfig config) {
    final theme = Theme.of(context);
    final colors = theme.colorScheme;
    final awaiting = _savedAwaitingRead;
    final status = awaiting == null
        ? config.status(online: widget.online)
        : VoiceStudioStatus.pending;
    final confirmed = config.applied;
    final desired = awaiting?.name ?? _snapshotName(config.desired);
    final title = confirmed == null ? desired : _snapshotName(confirmed);
    final heading = switch (status) {
      VoiceStudioStatus.pending when confirmed != null => 'Xác nhận gần nhất',
      VoiceStudioStatus.pending => 'Giọng đã lưu',
      _ => 'Giọng hiện tại',
    };
    final sync = switch (status) {
      VoiceStudioStatus.applied => null,
      VoiceStudioStatus.original => status.label,
      VoiceStudioStatus.pending => [
          if (!widget.online) 'Robot ngoại tuyến',
          if (widget.online || awaiting != null || !config.matchingAck)
            desired == title ? 'Chờ áp dụng' : 'Chờ áp dụng · $desired',
        ].join(' · '),
    };
    return DecoratedBox(
      decoration: BoxDecoration(
        color: colors.surfaceContainerHighest,
        borderRadius: BorderRadius.circular(16),
      ),
      child: Padding(
        padding: const EdgeInsets.all(12),
        child: Row(crossAxisAlignment: CrossAxisAlignment.center, children: [
          _avatar(46),
          const SizedBox(width: 12),
          Expanded(
            child:
                Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
              Text(heading,
                  style: theme.textTheme.labelMedium
                      ?.copyWith(color: colors.onSurfaceVariant)),
              const SizedBox(height: 1),
              Text(title,
                  style: theme.textTheme.titleLarge
                      ?.copyWith(fontWeight: FontWeight.w700)),
              if (sync != null) ...[
                const SizedBox(height: 3),
                Semantics(
                  liveRegion: true,
                  child: Text(sync,
                      key: const ValueKey('voice-studio-status'),
                      style: theme.textTheme.bodySmall?.copyWith(
                          color: status == VoiceStudioStatus.pending
                              ? _accentInk(context)
                              : colors.onSurfaceVariant,
                          fontWeight: FontWeight.w600)),
                ),
              ],
            ]),
          ),
          if (status == VoiceStudioStatus.applied) ...[
            const SizedBox(width: 8),
            Semantics(
              liveRegion: true,
              label: status.label,
              child: Tooltip(
                message: status.label,
                excludeFromSemantics: true,
                child: Icon(Icons.check_circle_rounded,
                    size: 20, color: _accentInk(context)),
              ),
            ),
          ],
        ]),
      ),
    );
  }

  Widget _voiceRow(BuildContext context, VoiceStudioPreset preset) {
    final theme = Theme.of(context);
    final colors = theme.colorScheme;
    final selected = preset.id ==
        (_presetId ?? (_presetEdited ? null : _config?.desired['preset_id']));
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
          : colors.surface,
      child: Row(children: [
        Expanded(
          child: Semantics(
            button: true,
            enabled: select != null,
            selected: selected,
            label: description.isEmpty ? name : '$name. $description',
            onTap: select,
            excludeSemantics: true,
            child: InkWell(
              key: ValueKey('voice-preset-${preset.id}'),
              onTap: select,
              child: Padding(
                padding: const EdgeInsets.fromLTRB(12, 8, 4, 8),
                child: Row(children: [
                  _avatar(36),
                  const SizedBox(width: 10),
                  Expanded(
                      child: Column(
                          crossAxisAlignment: CrossAxisAlignment.start,
                          children: [
                        Text(name,
                            style: theme.textTheme.titleSmall
                                ?.copyWith(fontWeight: FontWeight.w700)),
                        if (description.isNotEmpty)
                          Text(description,
                              maxLines: 1,
                              overflow: TextOverflow.ellipsis,
                              style: theme.textTheme.bodySmall
                                  ?.copyWith(color: colors.onSurfaceVariant)),
                      ])),
                  const SizedBox(width: 6),
                  SizedBox.square(
                      dimension: 20,
                      child: selected
                          ? Icon(Icons.check_rounded,
                              size: 19, color: _accentInk(context))
                          : null),
                ]),
              ),
            ),
          ),
        ),
        Padding(
          padding: const EdgeInsets.only(right: 6),
          child: IconButton(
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
              foregroundColor: _accentInk(context),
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
      ExpansionTile(
        tilePadding: const EdgeInsets.symmetric(horizontal: 2),
        shape: const Border(),
        collapsedShape: const Border(),
        minTileHeight: 48,
        title: const Text('Tùy chọn giọng'),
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
                title: const Text('Profile theo ACK'), subtitle: Text(profile)),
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
      );

  @override
  Widget build(BuildContext context) {
    final config = _config;
    final theme = Theme.of(context);
    final colors = theme.colorScheme;
    final light = theme.brightness == Brightness.light;
    final presets = [
      ..._catalog.where((preset) => preset.voice == 'Zephyr'),
      ..._catalog.where((preset) => preset.voice != 'Zephyr'),
    ];
    final notice = _notice ?? _readError;
    return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
      Semantics(
          header: true,
          child: Text('Giọng của Nemo',
              style: theme.textTheme.titleLarge
                  ?.copyWith(fontWeight: FontWeight.w700))),
      const SizedBox(height: 10),
      if (config != null) ...[
        _hero(context, config),
        const SizedBox(height: 10),
        if (presets.isEmpty)
          const Padding(
              padding: EdgeInsets.symmetric(vertical: 8),
              child: Text('Chưa có giọng nào để chọn.'))
        else
          Semantics(
            container: true,
            explicitChildNodes: true,
            label: 'Chọn giọng',
            child: ClipRRect(
              borderRadius: BorderRadius.circular(16),
              child: Column(children: [
                for (final (i, preset) in presets.indexed) ...[
                  if (i > 0)
                    Divider(
                        height: 1,
                        thickness: 1,
                        color: colors.outlineVariant.withValues(alpha: .55)),
                  _voiceRow(context, preset),
                ],
              ]),
            ),
          ),
      ] else if (_busy && !_accessLost)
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
        if (_dirty)
          Padding(
            padding: const EdgeInsets.only(top: 8),
            child: Semantics(
                liveRegion: true,
                child: Text(
                    _presetEdited && _presetId == null
                        ? 'Chưa lưu · Giọng mặc định'
                        : _overrideEdited
                            ? 'Chưa lưu · ${_override == 'bypass' ? 'Bản gốc' : 'Theo preset'}'
                            : 'Chưa lưu',
                    key: const ValueKey('voice-studio-draft-voice'),
                    style: theme.textTheme.bodySmall?.copyWith(
                        color: _accentInk(context),
                        fontWeight: FontWeight.w600))),
          ),
        const SizedBox(height: 10),
        FilledButton(
          onPressed: _canEdit && _dirty ? _save : null,
          style: FilledButton.styleFrom(
            minimumSize: const Size.fromHeight(48),
            backgroundColor: NemoTheme.accent,
            foregroundColor: NemoTheme.accentInk,
            disabledBackgroundColor:
                light ? NemoTheme.disabledLightBg : NemoTheme.disabledDarkBg,
            disabledForegroundColor:
                light ? NemoTheme.disabledLightInk : NemoTheme.disabledDarkInk,
          ),
          child: const Text('Áp dụng'),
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
    ]);
  }
}
