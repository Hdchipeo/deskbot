import 'dart:async';
import 'dart:typed_data';

import 'package:dio/dio.dart';
import 'package:flutter/material.dart';

import '../../core/network/ws_client.dart';
import '../../core/theme/nemo_theme.dart';
import 'voice_assistant_card.dart';
import 'voice_preview_player.dart';
import 'voice_studio_api.dart';

class VoiceStudioPanel extends StatefulWidget {
  const VoiceStudioPanel({
    super.key,
    required this.deviceId,
    required this.api,
    required this.ws,
    required this.online,
  });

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
  String _mode = 'nemo_pilot';
  String? _presetId, _override, _notice, _readError;
  ({int version, String mode, String? presetId})? _savedAwaitingRead;
  bool _wakeGreeting = false;
  bool _modeEdited = false,
      _presetEdited = false,
      _overrideEdited = false,
      _wakeGreetingEdited = false;
  bool _visible = false, _foreground = true, _busy = false, _reload = false;
  bool _accessLost = false, _legacy = false;
  final _personalityController = TextEditingController();
  VoiceConversation _conversation =
      (role: 'vi_general', language: 'vi-VN', personality: '');
  int? _editVersion, _lastSavedVersion, _playing, _paused;
  int _playGeneration = 0;
  final Map<String, Map<bool, Uint8List>> _previewCache = {};
  final Set<String> _previewAttempted = {}, _previewLoading = {};
  Map<bool, Uint8List> get _clips => _audition == null
      ? const {}
      : _previewCache[_sampleKey(_audition!)] ?? const {};
  String _sampleKey(VoiceStudioPreset p) =>
      '${p.id}:${p.revision}:${p.previewVersion}';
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
    _personalityController.dispose();
    _events?.cancel();
    _connection?.cancel();
    _poll?.cancel();
    super.dispose();
  }

  bool get _conversationEdited =>
      _config != null && _conversation != _config!.conversation;
  bool get _dirty =>
      _modeEdited ||
      _presetEdited ||
      _overrideEdited ||
      _conversationEdited ||
      _wakeGreetingEdited;
  bool get _canEdit => !_busy && _savedAwaitingRead == null;

  void _clearAudio() {
    _audition = null;
    _compare = _raw = false;
    _stopPlayback();
  }

  void _resetPreviewCache() {
    _previewRequest?.cancel();
    _previewRequest = null;
    _previewCache.clear();
    _previewAttempted.clear();
    _previewLoading.clear();
    _clearAudio();
  }

  void _stopPlayback() {
    ++_playGeneration;
    _playback?.cancel();
    if (_playing != null || _paused != null) unawaited(_player.stop());
    _playing = _paused = null;
  }

  void _resetDraft(VoiceStudioConfig config) {
    _mode = config.mode;
    _presetId = config.presetId;
    _override = config.override;
    _wakeGreeting = config.wakeGreetingEnabled;
    _modeEdited =
        _presetEdited = _overrideEdited = _wakeGreetingEdited = false;
    _editVersion = config.version;
    _conversation = config.conversation;
    if (_personalityController.text != _conversation.personality) {
      _personalityController.text = _conversation.personality;
    }
  }

  VoiceStudioPreset? _findPreset(Object? id, [Object? revision]) {
    for (final preset in _catalog) {
      if (preset.id == id &&
          (revision == null || preset.revision == revision)) {
        return preset;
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
      final audition = _audition;
      final awaiting = _savedAwaitingRead;
      final hadEdits = _dirty;
      final conversationEdited = _conversationEdited;
      if (awaiting != null &&
          previous?.epoch == config.epoch &&
          config.version < awaiting.version) {
        return;
      }
      setState(() {
        _accessLost = false;
        _legacy = false;
        _readError = null;
        _config = config;
        _catalog = presets;
        _savedAwaitingRead = null;
        if (config.matchingAck || config.isXiaoZhi) _lastSavedVersion = null;
        if (previous != null && config.epoch != previous.epoch) {
          _lastSavedVersion = null;
          _resetDraft(config);
          _resetPreviewCache();
          _notice = 'Quyền sở hữu đã thay đổi. Đã tải lại cấu hình.';
        } else if (!hadEdits || awaiting != null) {
          _resetDraft(config);
        } else {
          if (!_modeEdited) _mode = config.mode;
          if (!_presetEdited) _presetId = config.presetId;
          if (!_overrideEdited) _override = config.override;
          if (!conversationEdited) {
            _conversation = config.conversation;
            if (_personalityController.text != _conversation.personality) {
              _personalityController.text = _conversation.personality;
            }
          }
          if (!_wakeGreetingEdited) _wakeGreeting = config.wakeGreetingEnabled;
          if (conflict) _editVersion = config.version;
        }
        if (previous?.desired['snapshot_hash'] !=
                config.desired['snapshot_hash'] ||
            (audition != null &&
                !presets.any((p) => _sampleKey(p) == _sampleKey(audition)))) {
          _clearAudio();
        }
        if (conflict && hadEdits) {
          _notice = 'Cấu hình đã đổi ở nơi khác. Kiểm tra rồi bấm Áp dụng lại.';
        }
      });
      unawaited(_prefetch(presets));
    } on DioException catch (error) {
      if (!mounted || CancelToken.isCancel(error)) return;
      final status = error.response?.statusCode;
      setState(() {
        if (status == 401 || status == 403 || status == 404) {
          _legacy = status == 404;
          _accessLost = !_legacy;
          _notice = null;
          _savedAwaitingRead = null;
          _resetPreviewCache();
          _config = null;
          _catalog = [];
          _mode = 'nemo_pilot';
          _presetId = _override = null;
          _wakeGreeting = false;
          _modeEdited =
              _presetEdited = _overrideEdited = _wakeGreetingEdited = false;
          _editVersion = _lastSavedVersion = null;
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
      if (_modeEdited) 'mode': _mode,
      if (_presetEdited) 'sound_preset_id': _presetId,
      if (_presetEdited && config.pinnedRevision != null)
        'pinned_revision': null,
      if (_overrideEdited) 'dsp_override': _override,
      if (_conversationEdited)
        'conversation': {
          'role': _conversation.role,
          'language': _conversation.language,
          'personality': _conversation.personality,
        },
      if (_wakeGreetingEdited) 'wake_greeting_enabled': _wakeGreeting,
    };
    final savedMode = _modeEdited ? _mode : config.mode;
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
        _modeEdited =
            _presetEdited = _overrideEdited = _wakeGreetingEdited = false;
        _lastSavedVersion = editVersion + 1;
        _savedAwaitingRead = (
          version: editVersion + 1,
          mode: savedMode,
          presetId: savedPreset,
        );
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
        404 => 'Chưa có mẫu nghe thử',
        409 => 'Phiên bản mẫu đã đổi. Tải lại để thử lại.',
        429 => 'Đã hết hạn mức nghe thử. Hãy thử lại sau.',
        202 => 'Mẫu đang được xử lý. Hãy thử lại sau.',
        _ => 'Chưa kết nối được dịch vụ. Hãy thử lại.',
      };

  bool _previewMatchesConversation(VoiceStudioPreset preset) =>
      _conversation.role != 'english_practice' &&
      _conversation.language == preset.language &&
      (_config?.desired['model'] ?? 'gemini-live-1') == 'gemini-live-1';

  bool _usesOriginal(VoiceStudioPreset preset) =>
      preset.profile == 'bypass' ||
      (_override == 'bypass' &&
          preset.id == (_presetId ?? _config?.desired['preset_id']));

  List<VoiceStudioPreset> _choices(List<VoiceStudioPreset> catalog) {
    final calm = catalog.where((preset) => preset.id == 'sadachbia-06');
    return [
      ...catalog.where((preset) => preset.id == 'zephyr-b'),
      if (calm.isNotEmpty)
        calm.first
      else
        ...catalog.where((preset) => preset.id == 'sadachbia-bypass').take(1),
    ];
  }

  Future<void> _prefetch(List<VoiceStudioPreset> presets) async {
    if (!_foreground || !_visible) return;
    final eligible = _choices(presets)
        .where((p) => p.hasPreview && p.previewVersion != null)
        .toList();
    final keys = eligible.map(_sampleKey).toSet();
    _previewCache.removeWhere((key, _) => !keys.contains(key));
    _previewAttempted.retainAll(keys);
    final fresh = eligible
        .where((p) =>
            !_previewAttempted.contains(_sampleKey(p)) &&
            !_previewLoading.contains(_sampleKey(p)))
        .toList();
    if (fresh.isEmpty) return;
    final token = _previewRequest ??= CancelToken();
    setState(() {
      for (final preset in fresh) {
        _previewAttempted.add(_sampleKey(preset));
        _previewLoading.add(_sampleKey(preset));
      }
    });
    await Future.wait(fresh.map((preset) async {
      final key = _sampleKey(preset);
      try {
        final samples = await Future.wait([
          widget.api.preview(widget.deviceId, preset, raw: true, token: token),
          if (preset.profile != 'bypass')
            widget.api
                .preview(widget.deviceId, preset, raw: false, token: token),
        ]);
        if (mounted &&
            !token.isCancelled &&
            _catalog.any((item) => _sampleKey(item) == key)) {
          setState(() =>
              _previewCache[key] = {true: samples.first, false: samples.last});
        }
      } on DioException {
        // No alternate voice or local TTS. Manual reload can retry missing cache.
      } finally {
        if (mounted && !token.isCancelled) {
          setState(() => _previewLoading.remove(key));
        }
      }
    }));
  }

  void _listen(VoiceStudioPreset preset) {
    if (!_previewCache.containsKey(_sampleKey(preset))) return;
    if (_audition?.id != preset.id || _audition?.revision != preset.revision) {
      setState(() {
        _clearAudio();
        _audition = preset;
        _raw = _usesOriginal(preset);
      });
    }
    unawaited(_play(_raw ? 0 : 1));
  }

  void _changeVariant(bool raw) {
    if (raw == _raw) return;
    setState(() {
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

  String _friendlyName(VoiceStudioPreset preset) => switch (preset.id) {
        'zephyr-b' => 'Nemo Thân Thiện',
        'sadachbia-06' || 'sadachbia-bypass' => 'Nemo Điềm Tĩnh',
        _ => preset.label,
      };

  Widget _voices(BuildContext context, VoiceStudioConfig config) {
    final c = context.nemoColors;
    final awaiting = _savedAwaitingRead;
    final activeMode = awaiting?.mode ?? config.mode;
    final desiredId =
        awaiting == null ? config.desired['preset_id'] : awaiting.presetId;
    final desired = activeMode == 'nemo_pilot'
        ? _findPreset(
            desiredId, awaiting == null ? config.desired['revision'] : null)
        : null;
    final status = config.status(online: widget.online);
    final pending = awaiting != null ||
        (activeMode == 'nemo_pilot' &&
            status == VoiceStudioStatus.pending &&
            (desiredId != null ||
                config.applied != null ||
                _lastSavedVersion == config.version));
    final currentLabel =
        status == VoiceStudioStatus.original ? status.label : 'Đang dùng';

    final statuses = <String, String>{
      if (widget.online && activeMode == 'nemo_pilot' && desired != null && pending)
        desired.id: 'Chờ áp dụng',
      if (widget.online &&
          activeMode == 'nemo_pilot' &&
          desired != null &&
          !pending &&
          config.matchingAck)
        desired.id: currentLabel,
    };

    // Single concise truthful sync summary line below the list.
    final String? syncLine = !widget.online
        ? 'Ngoại tuyến · Đang hiển thị cấu hình đã lưu'
        : activeMode == 'xiaozhi'
            ? 'Đã chọn XiaoZhi · Áp dụng ở phiên kế tiếp'
            : desired == null && pending
                ? (desiredId == null
                    ? 'Chờ áp dụng · Giọng mặc định'
                    : 'Chờ áp dụng')
                : desired == null && config.matchingAck
                    ? (desiredId == null
                        ? 'Giọng mặc định · $currentLabel'
                        : currentLabel)
                    : null;

    final presets = _choices(_catalog);
    final xiaoZhiActive = activeMode == 'xiaozhi';
    final xiaoZhiDraftSelected = _modeEdited && _mode == 'xiaozhi';

    return Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
      Semantics(
        container: true,
        explicitChildNodes: true,
        label: 'Chọn giọng',
        child: Column(children: [
          for (final (i, preset) in presets.indexed) ...[
            if (i > 0) Divider(height: 1, thickness: 1, color: c.border),
            _voiceRow(
              context,
              preset,
              sync: statuses[preset.id],
              activeConfirmed: !xiaoZhiActive &&
                  !_modeEdited &&
                  !_presetEdited &&
                  desired?.id == preset.id &&
                  config.matchingAck,
            ),
          ],
          if (presets.isNotEmpty)
            Divider(height: 1, thickness: 1, color: c.border),
          _xiaoZhiRow(
            context,
            selected: xiaoZhiDraftSelected,
            active: xiaoZhiActive && !xiaoZhiDraftSelected,
          ),
        ]),
      ),
      if (syncLine != null)
        Padding(
          padding: const EdgeInsets.only(top: 10),
          child: Semantics(
            liveRegion: true,
            child: Text(
              syncLine,
              key: const ValueKey('voice-studio-status'),
              style: Theme.of(context)
                  .textTheme
                  .bodySmall
                  ?.copyWith(color: c.textSecondary),
            ),
          ),
        ),
    ]);
  }

  Widget _voiceRow(
    BuildContext context,
    VoiceStudioPreset preset, {
    required String? sync,
    required bool activeConfirmed,
  }) {
    final c = context.nemoColors;
    final textTheme = Theme.of(context).textTheme;
    final draftSelected =
        (_presetEdited || _modeEdited) &&
        _mode == 'nemo_pilot' &&
        preset.id == _presetId;
    final inUse =
        sync == 'Đang dùng' || sync == VoiceStudioStatus.original.label;
    final listening = _audition?.id == preset.id;
    final sampleKey = _sampleKey(preset);
    final matchesConversation = _previewMatchesConversation(preset);
    final loading = matchesConversation && _previewLoading.contains(sampleKey);
    final ready = matchesConversation && _previewCache.containsKey(sampleKey);
    final playing = listening && _playing != null;
    final name = _friendlyName(preset);

    final VoidCallback? select = !_canEdit
        ? null
        : () => setState(() {
              _clearAudio();
              _mode = 'nemo_pilot';
              _modeEdited = _mode != _config?.mode;
              _presetId = preset.id;
              _presetEdited = _presetId != _config?.presetId ||
                  _config?.pinnedRevision != null;
            });

    return Material(
      color: draftSelected ? c.accentWash : Colors.transparent,
      borderRadius: BorderRadius.circular(NemoTheme.radiusControl),
      child: Row(
        crossAxisAlignment: CrossAxisAlignment.center,
        children: [
          Expanded(
            child: Semantics(
              button: true,
              enabled: select != null,
              selected: draftSelected || activeConfirmed,
              label: [
                name,
                if (draftSelected) 'Đã chọn, chưa lưu',
                if (!ready && !loading) 'Chưa có mẫu nghe thử',
                if (sync != null) sync,
              ].join('. '),
              liveRegion: sync != null,
              onTap: select,
              excludeSemantics: true,
              child: InkWell(
                key: ValueKey('voice-preset-${preset.id}'),
                onTap: select,
                borderRadius: BorderRadius.circular(NemoTheme.radiusControl),
                child: Container(
                  constraints: const BoxConstraints(
                    minHeight: NemoTheme.minRowHeight,
                  ),
                  padding: const EdgeInsets.symmetric(horizontal: 4, vertical: 8),
                  child: Row(
                    crossAxisAlignment: CrossAxisAlignment.center,
                    children: [
                      Expanded(
                        child: Text(
                          name,
                          maxLines: 1,
                          overflow: TextOverflow.ellipsis,
                          style: textTheme.titleSmall?.copyWith(
                            fontSize: 15.5,
                            color: c.textPrimary,
                          ),
                        ),
                      ),
                      if (draftSelected) ...[
                        const SizedBox(width: 6),
                        Icon(
                          Icons.check_rounded,
                          key: ValueKey('voice-row-draft-${preset.id}'),
                          size: 20,
                          color: c.accentText,
                        ),
                      ],
                      if (sync != null) ...[
                        const SizedBox(width: 6),
                        DecoratedBox(
                          key: ValueKey('voice-row-badge-${preset.id}'),
                          decoration: BoxDecoration(
                            color: inUse ? c.accentWash : c.subtleSurface,
                            borderRadius: BorderRadius.circular(6),
                          ),
                          child: Padding(
                            padding: const EdgeInsets.symmetric(
                              horizontal: 7,
                              vertical: 3,
                            ),
                            child: Text(
                              sync,
                              key: ValueKey('voice-row-sync-${preset.id}'),
                              maxLines: 1,
                              overflow: TextOverflow.ellipsis,
                              style: textTheme.labelSmall?.copyWith(
                                fontSize: 11.5,
                                color: inUse ? c.accentText : c.textSecondary,
                                fontWeight: FontWeight.w600,
                              ),
                            ),
                          ),
                        ),
                      ],
                    ],
                  ),
                ),
              ),
            ),
          ),
          IconButton(
            key: ValueKey('voice-listen-${preset.id}'),
            tooltip: loading
                ? 'Đang tải mẫu $name'
                : !ready
                    ? 'Chưa có mẫu nghe thử'
                    : playing
                        ? 'Tạm dừng $name'
                        : listening && _paused != null
                            ? 'Phát tiếp $name'
                            : 'Nghe thử $name',
            style: IconButton.styleFrom(
              foregroundColor: c.accent,
              minimumSize: const Size.square(NemoTheme.minTouchTarget),
              tapTargetSize: MaterialTapTargetSize.padded,
            ),
            onPressed: ready && !loading ? () => _listen(preset) : null,
            icon: loading
                ? SizedBox.square(
                    dimension: 18,
                    child: CircularProgressIndicator(
                      strokeWidth: 2,
                      color: c.accent,
                    ),
                  )
                : Icon(
                    playing
                        ? Icons.pause_circle_outline_rounded
                        : Icons.play_circle_outline_rounded,
                    size: 26,
                  ),
          ),
        ],
      ),
    );
  }

  /// Explicit legacy XiaoZhi (DeepSeek) engine choice — independent of fallback.
  /// Never plays unrelated TTS or Gemini preview samples.
  Widget _xiaoZhiRow(
    BuildContext context, {
    required bool selected,
    required bool active,
  }) {
    final c = context.nemoColors;
    final textTheme = Theme.of(context).textTheme;
    final VoidCallback? onTap = !_canEdit
        ? null
        : () => setState(() {
              _clearAudio();
              _mode = 'xiaozhi';
              _modeEdited = _mode != _config?.mode;
            });

    return Material(
      color: selected ? c.accentWash : Colors.transparent,
      borderRadius: BorderRadius.circular(NemoTheme.radiusControl),
      child: Row(
        crossAxisAlignment: CrossAxisAlignment.center,
        children: [
          Expanded(
            child: Semantics(
              button: true,
              enabled: onTap != null,
              selected: selected || active,
              label: [
                'XiaoZhi (DeepSeek)',
                if (selected) 'Đã chọn, chưa lưu',
                if (active) 'Đã chọn',
                'Chưa hỗ trợ nghe thử',
              ].join('. '),
              onTap: onTap,
              excludeSemantics: true,
              child: InkWell(
                key: const ValueKey('voice-preset-xiaozhi'),
                onTap: onTap,
                borderRadius: BorderRadius.circular(NemoTheme.radiusControl),
                child: Container(
                  constraints: const BoxConstraints(
                    minHeight: NemoTheme.minRowHeight,
                  ),
                  padding: const EdgeInsets.symmetric(horizontal: 4, vertical: 8),
                  child: Row(
                    crossAxisAlignment: CrossAxisAlignment.center,
                    children: [
                      Expanded(
                        child: Text(
                          'XiaoZhi (DeepSeek)',
                          maxLines: 2,
                          overflow: TextOverflow.ellipsis,
                          style: textTheme.titleSmall?.copyWith(
                            fontSize: 15.5,
                            color: c.textPrimary,
                          ),
                        ),
                      ),
                      if (selected) ...[
                        const SizedBox(width: 8),
                        Icon(
                          Icons.check_rounded,
                          key: const ValueKey('voice-row-draft-xiaozhi'),
                          size: 20,
                          color: c.accentText,
                        ),
                      ],
                      if (active) ...[
                        const SizedBox(width: 8),
                        DecoratedBox(
                          key: const ValueKey('voice-row-badge-xiaozhi'),
                          decoration: BoxDecoration(
                            color: c.subtleSurface,
                            borderRadius: BorderRadius.circular(6),
                          ),
                          child: Padding(
                            padding: const EdgeInsets.symmetric(
                              horizontal: 8,
                              vertical: 3,
                            ),
                            child: Text(
                              'Đã chọn',
                              key: const ValueKey('voice-row-sync-xiaozhi'),
                              maxLines: 1,
                              overflow: TextOverflow.ellipsis,
                              style: textTheme.labelSmall?.copyWith(
                                color: c.textSecondary,
                                fontWeight: FontWeight.w600,
                              ),
                            ),
                          ),
                        ),
                      ],
                    ],
                  ),
                ),
              ),
            ),
          ),
          IconButton(
            key: const ValueKey('voice-listen-xiaozhi'),
            tooltip: 'Chưa hỗ trợ nghe thử',
            style: IconButton.styleFrom(
              minimumSize: const Size.square(NemoTheme.minTouchTarget),
              tapTargetSize: MaterialTapTargetSize.padded,
            ),
            onPressed: null,
            icon: Icon(
              Icons.play_disabled_rounded,
              size: 22,
              color: c.textMuted,
            ),
          ),
        ],
      ),
    );
  }

  Widget _comparison(BuildContext context, VoiceStudioPreset preset) {
    final c = context.nemoColors;
    return Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      children: [
        TextButton.icon(
          style: TextButton.styleFrom(
            foregroundColor: c.accentText,
            minimumSize: const Size(NemoTheme.minTouchTarget, NemoTheme.minTouchTarget),
          ),
          onPressed: () => setState(() => _compare = !_compare),
          icon: Icon(
            _compare ? Icons.expand_less_rounded : Icons.expand_more_rounded,
            size: 18,
          ),
          label: const Text('So sánh hai bản nghe'),
        ),
        if (_compare)
          Padding(
            padding: const EdgeInsets.symmetric(horizontal: 10),
            child: Semantics(
              container: true,
              label: 'So sánh ${_friendlyName(preset)}',
              child: Wrap(
                spacing: 8,
                children: [
                  ChoiceChip(
                    label: const Text('Bản gốc'),
                    selected: _raw,
                    onSelected: (_) => _changeVariant(true),
                  ),
                  ChoiceChip(
                    label: const Text('Bản Nemo'),
                    selected: !_raw,
                    onSelected: (_) => _changeVariant(false),
                  ),
                ],
              ),
            ),
          ),
      ],
    );
  }

  Widget _conversationOptions(BuildContext context, VoiceStudioConfig config) {
    final c = context.nemoColors;
    return ExpansionTileTheme(
      data: NemoTheme.customizeAccordion,
      child: ExpansionTile(
        initiallyExpanded: false,
        title: Text(
          'Cách Nemo trò chuyện',
          style: Theme.of(context).textTheme.titleSmall?.copyWith(
                color: c.textPrimary,
              ),
        ),
        tilePadding: EdgeInsets.zero,
        childrenPadding: const EdgeInsets.only(bottom: 8),
        children: [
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
                          _wakeGreeting != _config?.wakeGreetingEnabled;
                    }),
          ),
          const SizedBox(height: 8),
          DropdownButtonFormField<String>(
            key: ValueKey(('role', _conversation.role)),
            initialValue: _conversation.role,
            isExpanded: true,
            decoration: const InputDecoration(labelText: 'Vai trò'),
            items: const [
              DropdownMenuItem(
                  value: 'vi_general', child: Text('Trò chuyện tự nhiên')),
              DropdownMenuItem(
                  value: 'english_practice', child: Text('Luyện tiếng Anh')),
            ],
            onChanged: !_canEdit
                ? null
                : (role) {
                    if (role == null) return;
                    setState(() {
                      _clearAudio();
                      _conversation = (
                        role: role,
                        language: _conversation.language,
                        personality: _conversation.personality
                      );
                    });
                  },
          ),
          const SizedBox(height: 12),
          DropdownButtonFormField<String>(
            key: ValueKey(('lang', _conversation.role, _conversation.language)),
            initialValue: _conversation.role == 'english_practice'
                ? 'en-US'
                : _conversation.language,
            isExpanded: true,
            decoration: const InputDecoration(labelText: 'Ngôn ngữ'),
            items: const [
              DropdownMenuItem(value: 'vi-VN', child: Text('Tiếng Việt')),
              DropdownMenuItem(value: 'en-US', child: Text('Tiếng Anh')),
            ],
            onChanged: !_canEdit || _conversation.role == 'english_practice'
                ? null
                : (language) {
                    if (language == null) return;
                    setState(() {
                      _clearAudio();
                      _conversation = (
                        role: _conversation.role,
                        language: language,
                        personality: _conversation.personality
                      );
                    });
                  },
          ),
          const SizedBox(height: 12),
          TextField(
            controller: _personalityController,
            readOnly: !_canEdit,
            maxLength: 500,
            maxLines: 3,
            decoration: const InputDecoration(labelText: 'Tính cách'),
            onChanged: (text) => setState(() => _conversation = (
                  role: _conversation.role,
                  language: _conversation.language,
                  personality: text
                )),
          ),
          const SizedBox(height: 4),
          Align(
            alignment: Alignment.centerLeft,
            child: TextButton(
              onPressed: !_canEdit
                  ? null
                  : () => setState(() {
                        _clearAudio();
                        _mode = 'nemo_pilot';
                        _modeEdited = _mode != config.mode;
                        _presetId = _override = null;
                        _presetEdited = config.presetId != null ||
                            config.pinnedRevision != null;
                        _overrideEdited = config.override != null;
                      }),
              child: const Text('Khôi phục mặc định'),
            ),
          ),
        ],
      ),
    );
  }

  @override
  Widget build(BuildContext context) {
    if (_legacy) {
      return VoiceAssistantCard(
        deviceId: widget.deviceId,
        online: widget.online,
        api: widget.api.client,
        showPreview: false,
      );
    }
    final config = _config;
    final c = context.nemoColors;
    final textTheme = Theme.of(context).textTheme;
    final notice = _notice ?? _readError;

    return Card(
      margin: EdgeInsets.zero,
      clipBehavior: Clip.antiAlias,
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: [
            Semantics(
              header: true,
              child: Text(
                'Giọng của Nemo',
                style: textTheme.titleMedium?.copyWith(color: c.textPrimary),
              ),
            ),
            const SizedBox(height: 8),
            if (config != null)
              _voices(context, config)
            else if (_busy && !_accessLost)
              const LinearProgressIndicator(),
            if (notice != null)
              Padding(
                padding: const EdgeInsets.only(top: 8),
                child: Semantics(
                  liveRegion: true,
                  child: Text(
                    notice,
                    key: const ValueKey('voice-studio-notice'),
                    style: textTheme.bodySmall?.copyWith(color: c.textSecondary),
                  ),
                ),
              ),
            if (config != null) ...[
              if (_audition case final preset? when !_usesOriginal(preset))
                _comparison(context, preset),
              Divider(height: 20, color: c.border),
              _conversationOptions(context, config),
              AnimatedSize(
                alignment: Alignment.topCenter,
                duration: MediaQuery.disableAnimationsOf(context)
                    ? Duration.zero
                    : const Duration(milliseconds: 160),
                child: _dirty
                    ? Padding(
                        padding: const EdgeInsets.only(top: 12),
                        child: FilledButton(
                          onPressed: _canEdit ? _save : null,
                          style: FilledButton.styleFrom(
                            minimumSize: const Size.fromHeight(48),
                          ),
                          child: const Text('Áp dụng'),
                        ),
                      )
                    : const SizedBox.shrink(),
              ),
            ] else if (_readError != null && !_accessLost)
              Align(
                alignment: Alignment.centerLeft,
                child: TextButton(
                  onPressed: _busy ? null : _refresh,
                  child: const Text('Tải lại giọng Nemo'),
                ),
              ),
          ],
        ),
      ),
    );
  }
}
