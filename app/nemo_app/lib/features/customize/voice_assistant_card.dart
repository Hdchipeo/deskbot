import 'dart:async';

import 'package:dio/dio.dart';
import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';

import '../../core/models/nemo_models.dart';
import '../../core/network/api_client.dart';
import '../../core/network/ws_client.dart';
import '../../core/theme/nemo_theme.dart';
import 'voice_preview_player.dart';

typedef VoiceConfigLoader = Future<VoiceAssistantConfig> Function(
    String deviceId);
typedef VoiceConfigSaver = Future<({VoiceAssistantConfig config, bool pushed})>
    Function(
  String deviceId,
  Map<String, dynamic> payload,
);
typedef VoicePreviewHandler = Future<VoicePreviewResult> Function(
  String voice,
  String language,
);

/// Owner-approved stable per-device Voice Assistant settings card (Standard v1.1.2).
/// Used uniformly across Web, iOS, and Android for all authorized devices.
/// Never displays API keys, tokens, billing, or daily trial quota progress bars.
class VoiceAssistantCard extends StatefulWidget {
  const VoiceAssistantCard({
    super.key,
    required this.deviceId,
    required this.online,
    this.api,
    this.ws,
    this.loadConfig,
    this.saveConfig,
    this.previewVoice,
    this.showPreview = true,
  });

  final String deviceId;
  final bool online;
  final NemoApiClient? api;
  final NemoWsClient? ws;
  final VoiceConfigLoader? loadConfig;
  final VoiceConfigSaver? saveConfig;
  final VoicePreviewHandler? previewVoice;
  final bool showPreview;

  @override
  State<VoiceAssistantCard> createState() => _VoiceAssistantCardState();
}

class _VoiceAssistantCardState extends State<VoiceAssistantCard> {
  static const List<String> _legacyVoices = [
    '',
    'Puck',
    'Aoede',
    'Kore',
    'Charon',
    'Fenrir',
  ];

  static const List<MapEntry<String, String>> _rolePresets = [
    MapEntry(
      'Thân thiện',
      'Xưng hô thân mật, giọng ấm áp, trả lời ngắn gọn và tự nhiên.',
    ),
    MapEntry(
      'Gia sư Anh ngữ',
      'Giúp luyện giao tiếp tiếng Anh, nhẹ nhàng sửa lỗi ngữ pháp khi cần.',
    ),
    MapEntry(
      'Hài hước',
      'Vui tính, dí dỏm, hay đùa nhẹ nhàng để người dùng thư giãn.',
    ),
    MapEntry(
      'Trợ lý công việc',
      'Chuyên nghiệp, súc tích, đi thẳng vào trọng tâm vấn đề.',
    ),
  ];

  final TextEditingController _promptCtrl = TextEditingController();
  final VoicePreviewPlayer _previewPlayer = VoicePreviewPlayer();
  StreamSubscription<Map<String, dynamic>>? _events;
  StreamSubscription<WsConnectionState>? _connection;
  int _reqSeq = 0;
  bool _loading = true;
  bool _saving = false;
  bool _previewing = false;
  bool _lastPushed = false;
  String? _error;
  VoiceAssistantConfig? _config;

  String _mode = 'nemo_pilot';
  String _preset = 'vi_general';
  String _language = 'vi-VN';
  String _voice = '';
  double _idleSeconds = 20;
  bool _wakeGreeting = false;

  @override
  void initState() {
    super.initState();
    _bindSocket();
    _load();
  }

  @override
  void dispose() {
    _events?.cancel();
    _connection?.cancel();
    _previewPlayer.stop();
    _promptCtrl.dispose();
    super.dispose();
  }

  @override
  void didUpdateWidget(covariant VoiceAssistantCard oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.ws != widget.ws) {
      _events?.cancel();
      _connection?.cancel();
      _bindSocket();
    }
    if (oldWidget.deviceId != widget.deviceId) {
      _previewPlayer.stop();
      _lastPushed = false;
      _load();
    } else if (oldWidget.online != widget.online && widget.online) {
      if (!_saving && !_isDirty) {
        unawaited(_load(silent: true));
      }
    }
  }

  void _bindSocket() {
    final ws = widget.ws;
    if (ws == null) return;
    _events = ws.events.listen((event) {
      if (event['type'] == 'voice_config_updated' &&
          event['device_id'] == widget.deviceId &&
          !_saving &&
          !_isDirty) {
        unawaited(_load(silent: true));
      }
    });
    _connection = ws.connectionStates.listen((state) {
      if (state == WsConnectionState.connected && !_saving && !_isDirty) {
        unawaited(_load(silent: true));
      }
    });
  }

  bool get _isDirty {
    final cfg = _config;
    if (cfg == null) return false;
    return _mode != cfg.mode ||
        _preset != cfg.preset ||
        _language != cfg.language ||
        _voice != cfg.voice ||
        _promptCtrl.text.trim() != cfg.customPrompt ||
        _idleSeconds.round() != cfg.idleSeconds ||
        _wakeGreeting != cfg.wakeGreetingEnabled;
  }

  void _applyConfig(VoiceAssistantConfig cfg) {
    _config = cfg;
    _mode = cfg.mode == 'nemo_pilot' ? 'nemo_pilot' : 'xiaozhi';
    _preset =
        cfg.preset == 'english_practice' ? 'english_practice' : 'vi_general';
    _language = cfg.language == 'en-US' ? 'en-US' : 'vi-VN';
    _voice = cfg.voice;
    _idleSeconds = cfg.idleSeconds.clamp(10, 60).toDouble();
    _wakeGreeting = cfg.wakeGreetingEnabled;
    if (_promptCtrl.text != cfg.customPrompt) {
      _promptCtrl.text = cfg.customPrompt;
    }
  }

  Future<void> _togglePreview() async {
    if (_previewing) {
      await _previewPlayer.stop();
      if (mounted) setState(() => _previewing = false);
      return;
    }
    final locale = _preset == 'english_practice' ? 'en-US' : _language;
    setState(() => _previewing = true);
    try {
      final result = widget.previewVoice != null
          ? await widget.previewVoice!(_voice, locale)
          : await _previewPlayer.play(
              api: widget.api,
              voice: _voice,
              language: locale,
              allowFallback: !(_config?.trialVoices.contains(_voice) ?? false),
            );
      if (!mounted) return;
      if (!result.ok && result.message != null) {
        ScaffoldMessenger.of(context)
          ..clearSnackBars()
          ..showSnackBar(SnackBar(content: Text(result.message!)));
      } else if (result.usedFallback && result.message != null) {
        ScaffoldMessenger.of(context)
          ..clearSnackBars()
          ..showSnackBar(
            SnackBar(
              content: Text(result.message!),
              duration: const Duration(seconds: 2),
            ),
          );
      }
    } finally {
      if (mounted) setState(() => _previewing = false);
    }
  }

  Future<VoiceAssistantConfig> _defaultLoad(String deviceId) async {
    final resp = await widget.api!.raw
        .get<Map<String, dynamic>>('/api/v1/devices/$deviceId/voice-config');
    final raw = resp.data?['config'];
    if (raw is! Map) {
      throw StateError('Phản hồi cấu hình giọng nói không hợp lệ');
    }
    return VoiceAssistantConfig.fromJson(Map<String, dynamic>.from(raw));
  }

  Future<({VoiceAssistantConfig config, bool pushed})> _defaultSave(
    String deviceId,
    Map<String, dynamic> payload,
  ) async {
    final uri = '/api/v1/devices/$deviceId/voice-config';
    final resp = payload.containsKey('expected_config_version')
        ? await widget.api!.raw.patch<Map<String, dynamic>>(uri, data: payload)
        : await widget.api!.raw.put<Map<String, dynamic>>(uri, data: payload);
    final raw = resp.data?['config'];
    if (raw is! Map) {
      throw StateError('Không nhận được xác nhận cấu hình từ máy chủ');
    }
    return (
      config: VoiceAssistantConfig.fromJson(Map<String, dynamic>.from(raw)),
      pushed: resp.data?['pushed'] == true,
    );
  }

  Future<void> _load({bool silent = false}) async {
    final targetId = widget.deviceId;
    if (targetId.isEmpty) return;
    final req = ++_reqSeq;
    if (!silent) {
      setState(() {
        _loading = true;
        _error = null;
      });
    }
    try {
      final loader = widget.loadConfig ?? _defaultLoad;
      final cfg = await loader(targetId);
      if (!mounted || req != _reqSeq || widget.deviceId != targetId) return;
      setState(() {
        _applyConfig(cfg);
        _loading = false;
        _error = null;
      });
    } catch (error) {
      if (!mounted || req != _reqSeq || widget.deviceId != targetId) return;
      final status =
          error is DioException ? error.response?.statusCode : null;
      final message = switch (status) {
        401 || 403 => 'Phiên đăng nhập hoặc quyền thiết bị đã thay đổi.',
        404 => 'Máy chủ chưa hỗ trợ cài đặt giọng nói cho thiết bị này.',
        429 => 'Đã đạt giới hạn sử dụng lúc này. Thử lại sau hoặc chuyển sang DeepSeek.',
        _ => 'Chưa tải được cài đặt trợ lý giọng nói. Thử lại sau.',
      };
      setState(() {
        _loading = false;
        if (status == 401 || status == 403 || status == 404) {
          _config = null;
          _lastPushed = false;
        }
        if (!silent || _config == null) _error = message;
      });
    }
  }

  Future<void> _save() async {
    final targetId = widget.deviceId;
    if (targetId.isEmpty || _saving) return;
    final current = _config;
    if (current == null) return;
    final req = ++_reqSeq;
    final prompt = _promptCtrl.text.trim();
    final idle = _idleSeconds.round();
    final legacy = current.voiceCatalog.isEmpty;
    final payload = <String, dynamic>{
      if (!legacy) 'expected_config_version': current.configVersion,
      if (_mode != current.mode) 'mode': _mode,
      if (_preset != current.preset) 'preset': _preset,
      if (_language != current.language) 'language': _language,
      if (_voice != current.voice) 'voice': _voice,
      if (prompt != current.customPrompt) 'custom_prompt': prompt,
      if (idle != current.idleSeconds) 'idle_seconds': idle,
      if (_wakeGreeting != current.wakeGreetingEnabled)
        'wake_greeting_enabled': _wakeGreeting,
    };
    setState(() {
      _saving = true;
      _error = null;
    });
    try {
      final saver = widget.saveConfig ?? _defaultSave;
      final result = await saver(targetId, payload);
      if (!mounted || req != _reqSeq || widget.deviceId != targetId) return;
      setState(() {
        _lastPushed = result.pushed;
        _applyConfig(result.config);
        _saving = false;
      });
      ScaffoldMessenger.of(context)
        ..clearSnackBars()
        ..showSnackBar(
          SnackBar(
            content: Text(
              result.pushed
                  ? 'Đã lưu và gửi cài đặt kết nối tới Nemo'
                  : 'Đã lưu cấu hình. Giọng có hiệu lực ở phiên Nemo Voice tiếp theo.',
            ),
            duration: const Duration(seconds: 2),
          ),
        );
    } catch (error) {
      if (!mounted || req != _reqSeq || widget.deviceId != targetId) return;
      final status =
          error is DioException ? error.response?.statusCode : null;
      final conflict = status == 409;
      final message = switch (status) {
        409 => 'Cấu hình đã đổi trên thiết bị khác. Tải lại trước khi lưu.',
        429 =>
          'Đã đạt giới hạn sử dụng lúc này. Thử lại sau hoặc chuyển sang DeepSeek.',
        401 || 403 => 'Phiên đăng nhập hoặc quyền thiết bị đã thay đổi.',
        _ => 'Không lưu được cài đặt trợ lý giọng nói',
      };
      setState(() => _saving = false);
      ScaffoldMessenger.of(context)
        ..clearSnackBars()
        ..showSnackBar(
          SnackBar(
            content: Text(message),
            action: conflict
                ? SnackBarAction(label: 'Tải lại', onPressed: _load)
                : null,
          ),
        );
    }
  }

  ({String text, Color color}) _syncLine(
    VoiceAssistantConfig? cfg,
    NemoColors c,
  ) {
    if (!widget.online) {
      return (
        text: 'Ngoại tuyến · Đang hiển thị cấu hình đã lưu',
        color: c.textSecondary,
      );
    }
    if (_mode == 'xiaozhi') {
      return (
        text: _lastPushed
            ? 'Đã lưu · Đang dùng DeepSeek'
            : 'Đang dùng DeepSeek · Áp dụng ở phiên kế tiếp',
        color: c.textSecondary,
      );
    }
    final sync = cfg?.syncStatus;
    if (sync?.status == 'degraded') {
      return (
        text: 'Đang dùng giọng gốc ổn định',
        color: c.warningInk,
      );
    }
    final ackMatched = sync?.status == 'applied' &&
        (sync?.appliedVersion == null ||
            sync?.appliedVersion == cfg?.configVersion);
    if (ackMatched || _lastPushed) {
      return (
        text: 'Đã đồng bộ với Nemo',
        color: c.successInk,
      );
    }
    return (
      text: 'Đã lưu · Áp dụng ở phiên Nemo Voice tiếp theo',
      color: c.textSecondary,
    );
  }

  @override
  Widget build(BuildContext context) {
    final c = context.nemoColors;
    final cfg = _config;
    final gatewayEnabled = cfg?.gatewayEnabled ?? true;
    final quotaExhausted = cfg != null &&
        cfg.usageToday.limitSec > 0 &&
        cfg.usageToday.remainingSec <= 0;
    final statusLabel = !gatewayEnabled
        ? 'Tạm dừng'
        : (_mode == 'nemo_pilot' ? 'Nemo Voice' : 'DeepSeek');
    final statusColor = !gatewayEnabled
        ? c.warningInk
        : (_mode == 'nemo_pilot' ? c.success : c.textSecondary);
    final sync = _syncLine(cfg, c);

    return Card(
      child: Padding(
        padding: const EdgeInsets.all(18),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: [
            Row(
              children: [
                Expanded(
                  child: Text(
                    'Trợ lý giọng nói Nemo',
                    style: TextStyle(
                      fontSize: 18,
                      fontWeight: FontWeight.w700,
                      color: c.textPrimary,
                    ),
                  ),
                ),
                Container(
                  padding:
                      const EdgeInsets.symmetric(horizontal: 10, vertical: 5),
                  decoration: BoxDecoration(
                    color: statusColor.withValues(alpha: 0.12),
                    borderRadius: BorderRadius.circular(999),
                  ),
                  child: Text(
                    statusLabel,
                    style: TextStyle(
                      fontSize: 12,
                      fontWeight: FontWeight.w600,
                      color: statusColor,
                    ),
                  ),
                ),
              ],
            ),
            const SizedBox(height: 12),
            if (_loading)
              const Padding(
                padding: EdgeInsets.symmetric(vertical: 16),
                child: Center(child: CircularProgressIndicator()),
              )
            else if (_error != null && cfg == null)
              Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  Text(_error!, style: TextStyle(color: c.textSecondary)),
                  const SizedBox(height: 8),
                  OutlinedButton(
                    onPressed: _load,
                    child: const Text('Tải lại'),
                  ),
                ],
              )
            else ...[
              if (!gatewayEnabled)
                Container(
                  margin: const EdgeInsets.only(bottom: 12),
                  padding: const EdgeInsets.all(12),
                  decoration: BoxDecoration(
                    color: c.warningBg,
                    borderRadius: BorderRadius.circular(12),
                    border: Border.all(color: c.warningBorder),
                  ),
                  child: Text(
                    'Nemo Voice đang tạm bảo trì — robot tự dùng DeepSeek.',
                    style: TextStyle(
                      fontSize: 13,
                      color: c.warningInk,
                      height: 1.35,
                    ),
                  ),
                ),
              if (quotaExhausted)
                Container(
                  margin: const EdgeInsets.only(bottom: 12),
                  padding: const EdgeInsets.all(12),
                  decoration: BoxDecoration(
                    color: c.warningBg,
                    borderRadius: BorderRadius.circular(12),
                    border: Border.all(color: c.warningBorder),
                  ),
                  child: Text(
                    'Đã hết hạn mức giọng nói hôm nay — Nemo tự chuyển sang DeepSeek và sẽ đặt lại vào ngày mai.',
                    style: TextStyle(
                      fontSize: 13,
                      color: c.warningInk,
                      height: 1.35,
                    ),
                  ),
                ),
              SegmentedButton<String>(
                segments: const [
                  ButtonSegment(
                    value: 'nemo_pilot',
                    label: Text('Nemo Voice'),
                  ),
                  ButtonSegment(
                    value: 'xiaozhi',
                    label: Text('DeepSeek'),
                  ),
                ],
                selected: {_mode},
                onSelectionChanged: (s) => setState(() => _mode = s.first),
              ),
              if (_mode == 'nemo_pilot') ...[
                const SizedBox(height: 14),
                const Text(
                  'Phong cách trò chuyện',
                  style: TextStyle(fontWeight: FontWeight.w600),
                ),
                const SizedBox(height: 8),
                Wrap(
                  spacing: 8,
                  runSpacing: 6,
                  children: [
                    ChoiceChip(
                      label: const Text('Trợ lý tiếng Việt'),
                      selected: _preset == 'vi_general',
                      onSelected: (v) {
                        if (!v) return;
                        setState(() {
                          _preset = 'vi_general';
                          _language = 'vi-VN';
                        });
                      },
                    ),
                    ChoiceChip(
                      label: const Text('Luyện tiếng Anh'),
                      selected: _preset == 'english_practice',
                      onSelected: (v) {
                        if (!v) return;
                        setState(() {
                          _preset = 'english_practice';
                          _language = 'en-US';
                        });
                      },
                    ),
                  ],
                ),
                const SizedBox(height: 14),
                Row(
                  children: [
                    const Expanded(
                      child: Text(
                        'Giọng đọc',
                        style: TextStyle(fontWeight: FontWeight.w600),
                      ),
                    ),
                    if (widget.showPreview)
                      TextButton.icon(
                        onPressed: _togglePreview,
                        style: TextButton.styleFrom(
                          visualDensity: VisualDensity.compact,
                          padding: const EdgeInsets.symmetric(
                              horizontal: 10, vertical: 4),
                        ),
                        icon: _previewing
                            ? const SizedBox(
                                width: 14,
                                height: 14,
                                child:
                                    CircularProgressIndicator(strokeWidth: 2),
                              )
                            : const Icon(CupertinoIcons.speaker_2_fill,
                                size: 16),
                        label: Text(_previewing ? 'Dừng' : 'Nghe thử'),
                      ),
                  ],
                ),
                const SizedBox(height: 6),
                Wrap(
                  spacing: 8,
                  runSpacing: 6,
                  children: {
                    ...(cfg == null || cfg.voiceCatalog.isEmpty
                        ? _legacyVoices
                        : cfg.voiceCatalog),
                    if (cfg != null) cfg.voice,
                  }.map((v) {
                    final label = v.isEmpty ? 'Mặc định' : v;
                    return ChoiceChip(
                      label: Text(label),
                      selected: _voice == v,
                      onSelected: (selected) {
                        if (!selected) return;
                        setState(() => _voice = v);
                      },
                    );
                  }).toList(),
                ),
                const SizedBox(height: 14),
                const Text(
                  'Vai trò & phong cách (tùy chọn)',
                  style: TextStyle(fontWeight: FontWeight.w600),
                ),
                const SizedBox(height: 8),
                Wrap(
                  spacing: 6,
                  runSpacing: 6,
                  children: _rolePresets.map((entry) {
                    final selected = _promptCtrl.text.trim() == entry.value;
                    return ChoiceChip(
                      label: Text(entry.key),
                      selected: selected,
                      visualDensity: VisualDensity.compact,
                      onSelected: (v) {
                        setState(() {
                          _promptCtrl.text = v ? entry.value : '';
                        });
                      },
                    );
                  }).toList(),
                ),
                const SizedBox(height: 8),
                TextField(
                  controller: _promptCtrl,
                  minLines: 2,
                  maxLines: 3,
                  maxLength: 500,
                  onChanged: (_) => setState(() {}),
                  decoration: InputDecoration(
                    hintText:
                        'VD: Xưng hô thân mật, trả lời ngắn gọn, vui vẻ...',
                    isDense: true,
                    suffixIcon: _promptCtrl.text.isEmpty
                        ? null
                        : IconButton(
                            tooltip: 'Xóa',
                            onPressed: () =>
                                setState(() => _promptCtrl.clear()),
                            icon: Icon(
                              CupertinoIcons.clear_circled_solid,
                              size: 18,
                              color: c.textSecondary,
                            ),
                          ),
                  ),
                ),
                const SizedBox(height: 10),
                Row(
                  children: [
                    const Expanded(
                      child: Text(
                        'Tự đóng mic khi im lặng',
                        style: TextStyle(fontWeight: FontWeight.w600),
                      ),
                    ),
                    const SizedBox(width: 8),
                    Text(
                      '${_idleSeconds.round()} giây',
                      style: NemoTheme.monoStyle(color: c.accentText),
                    ),
                  ],
                ),
                Slider(
                  value: _idleSeconds,
                  min: 10,
                  max: 60,
                  divisions: 10,
                  onChanged: (v) => setState(() => _idleSeconds = v),
                ),
                SwitchListTile(
                  contentPadding: EdgeInsets.zero,
                  title: const Text(
                    'Lời chào khi đánh thức',
                    style: TextStyle(fontWeight: FontWeight.w600),
                  ),
                  subtitle: Text(
                    'Nemo tự chào ngắn khi bạn gọi tên.',
                    style: TextStyle(fontSize: 12, color: c.textSecondary),
                  ),
                  value: _wakeGreeting,
                  onChanged: (v) => setState(() => _wakeGreeting = v),
                ),
              ],
              const SizedBox(height: 8),
              Text(
                sync.text,
                key: const ValueKey('voice-sync-status'),
                style: TextStyle(
                  fontSize: 13,
                  fontWeight: FontWeight.w500,
                  color: sync.color,
                ),
              ),
              const SizedBox(height: 14),
              FilledButton.icon(
                onPressed: _saving ? null : _save,
                icon: const Icon(Icons.sync_rounded),
                label: Text(
                  _saving ? 'Đang lưu…' : 'Lưu cấu hình',
                ),
              ),
            ],
          ],
        ),
      ),
    );
  }
}
