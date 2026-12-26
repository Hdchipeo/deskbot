import 'package:dio/dio.dart';
import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';

import '../../core/models/nemo_models.dart';
import '../../core/network/api_client.dart';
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

/// Friendly per-device Voice Assistant settings card.
/// Never displays API keys, tokens, billing, or top-up controls.
class VoiceAssistantCard extends StatefulWidget {
  const VoiceAssistantCard({
    super.key,
    required this.deviceId,
    required this.online,
    this.api,
    this.loadConfig,
    this.saveConfig,
    this.previewVoice,
    this.showPreview = true,
  });

  final String deviceId;
  final bool online;
  final NemoApiClient? api;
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
  int _reqSeq = 0;
  bool _loading = true;
  bool _saving = false;
  bool _previewing = false;
  String? _error;
  VoiceAssistantConfig? _config;

  String _mode = 'nemo_pilot';
  String _preset = 'vi_general';
  String _language = 'vi-VN';
  String _voice = '';
  double _idleSeconds = 20;

  @override
  void initState() {
    super.initState();
    _load();
  }

  @override
  void dispose() {
    _previewPlayer.stop();
    _promptCtrl.dispose();
    super.dispose();
  }

  @override
  void didUpdateWidget(covariant VoiceAssistantCard oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.deviceId != widget.deviceId) {
      _previewPlayer.stop();
      _load();
    }
  }

  void _applyConfig(VoiceAssistantConfig cfg) {
    _config = cfg;
    _mode = cfg.mode == 'nemo_pilot' ? 'nemo_pilot' : 'xiaozhi';
    _preset =
        cfg.preset == 'english_practice' ? 'english_practice' : 'vi_general';
    _language = cfg.language == 'en-US' ? 'en-US' : 'vi-VN';
    _voice = cfg.voice;
    _idleSeconds = cfg.idleSeconds.clamp(10, 60).toDouble();
    _promptCtrl.text = cfg.customPrompt;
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

  Future<void> _load() async {
    final targetId = widget.deviceId;
    if (targetId.isEmpty) return;
    final req = ++_reqSeq;
    setState(() {
      _loading = true;
      _error = null;
    });
    try {
      final loader = widget.loadConfig ?? _defaultLoad;
      final cfg = await loader(targetId);
      if (!mounted || req != _reqSeq || widget.deviceId != targetId) return;
      setState(() {
        _applyConfig(cfg);
        _loading = false;
      });
    } catch (_) {
      if (!mounted || req != _reqSeq || widget.deviceId != targetId) return;
      setState(() {
        _loading = false;
        _error = 'Chưa tải được cài đặt trợ lý giọng nói. Thử lại sau.';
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
      final conflict =
          error is DioException && error.response?.statusCode == 409;
      setState(() => _saving = false);
      ScaffoldMessenger.of(context)
        ..clearSnackBars()
        ..showSnackBar(
          SnackBar(
            content: Text(
              conflict
                  ? 'Cấu hình đã đổi trên thiết bị khác. Tải lại trước khi lưu.'
                  : 'Không lưu được cài đặt trợ lý giọng nói',
            ),
            action: conflict
                ? SnackBarAction(label: 'Tải lại', onPressed: _load)
                : null,
          ),
        );
    }
  }

  @override
  Widget build(BuildContext context) {
    final cfg = _config;
    final gatewayEnabled = cfg?.gatewayEnabled ?? true;
    final statusLabel = !gatewayEnabled
        ? 'Tạm dừng'
        : (_mode == 'nemo_pilot' ? 'Nemo Voice' : 'DeepSeek');
    final statusColor = !gatewayEnabled
        ? NemoTheme.warnInk
        : (_mode == 'nemo_pilot' ? NemoTheme.good : NemoTheme.inkMuted);

    final usedMin = ((cfg?.usageToday.usedSec ?? 0) / 60.0).ceil();
    final limitSec = cfg?.usageToday.limitSec ?? 1800;
    final limitMin = limitSec > 0
        ? (limitSec / 60.0).round()
        : (cfg?.dailyMinutesLimit ?? 30);
    final progress = limitSec > 0
        ? ((cfg?.usageToday.usedSec ?? 0) / limitSec).clamp(0.0, 1.0)
        : 0.0;

    return Card(
      child: Padding(
        padding: const EdgeInsets.all(18),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: [
            Row(
              children: [
                const Expanded(
                  child: Text(
                    'Trợ lý giọng nói Nemo',
                    style: TextStyle(
                      fontSize: 18,
                      fontWeight: FontWeight.w700,
                      color: NemoTheme.ink,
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
                  Text(_error!,
                      style: const TextStyle(color: NemoTheme.inkMuted)),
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
                    color: NemoTheme.warnBg,
                    borderRadius: BorderRadius.circular(12),
                    border: Border.all(color: NemoTheme.warnBorder),
                  ),
                  child: const Text(
                    'Nemo Voice đang tạm bảo trì — robot tự dùng DeepSeek.',
                    style: TextStyle(
                      fontSize: 13,
                      color: NemoTheme.warnInk,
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
                            icon: const Icon(
                              CupertinoIcons.clear_circled_solid,
                              size: 18,
                              color: NemoTheme.inkMuted,
                            ),
                          ),
                  ),
                ),
                const SizedBox(height: 10),
                Row(
                  mainAxisAlignment: MainAxisAlignment.spaceBetween,
                  children: [
                    const Text(
                      'Tự đóng mic khi im lặng',
                      style: TextStyle(fontWeight: FontWeight.w600),
                    ),
                    Text(
                      '${_idleSeconds.round()} giây',
                      style: NemoTheme.monoStyle(color: NemoTheme.accentDeep),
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
              ],
              const SizedBox(height: 10),
              Text(
                'Hôm nay: $usedMin / $limitMin phút (Giai đoạn thử nghiệm)',
                style: const TextStyle(
                  fontSize: 13,
                  fontWeight: FontWeight.w500,
                  color: NemoTheme.inkMuted,
                ),
              ),
              const SizedBox(height: 6),
              ClipRRect(
                borderRadius: BorderRadius.circular(999),
                child: LinearProgressIndicator(
                  value: progress,
                  minHeight: 7,
                  backgroundColor: NemoTheme.border,
                  color: progress >= 0.9 ? NemoTheme.danger : NemoTheme.accent,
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
