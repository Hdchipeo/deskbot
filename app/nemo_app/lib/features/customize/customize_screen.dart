import 'dart:async';

import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/providers/app_providers.dart';
import '../../core/services/audio_ota_sync.dart';
import '../../core/theme/nemo_theme.dart';
import 'calibration_card.dart';
import 'lyrics_panel.dart';
import 'voice_assistant_card.dart';
import 'voice_studio_api.dart';
import 'voice_studio_panel.dart';

class CustomizeScreen extends ConsumerStatefulWidget {
  const CustomizeScreen({super.key});

  @override
  ConsumerState<CustomizeScreen> createState() => _CustomizeScreenState();
}

class _CustomizeScreenState extends ConsumerState<CustomizeScreen> {
  static const List<MapEntry<String, String>> _soundPacks = [
    MapEntry('nemo_cyber_future', 'Nemo Tương lai (Sci-Fi / Minion)'),
    MapEntry('droid_sci_fi', 'Robot Sci-Fi'),
    MapEntry('deskbot_core', 'Mặc định'),
    MapEntry('synth', 'Âm tổng hợp'),
  ];

  static const List<MapEntry<String, String>> _danceStyles = [
    MapEntry('auto', 'Tự động theo nhạc'),
    MapEntry('lofi_sway', 'Đung đưa nhẹ nhàng'),
    MapEntry('pop_bounce', 'Nhún nhảy vui tươi'),
    MapEntry('party_figure8', 'Sôi động tiệc tùng'),
    MapEntry('funk_double_tap', 'Nhịp Funk'),
    MapEntry('acoustic_drift', 'Êm dịu Acoustic'),
    MapEntry('waltz_glide', 'Uyển chuyển Waltz'),
    MapEntry('swing_sway', 'Lắc nhịp Swing'),
  ];

  static const List<int> _subFontSizes = [16, 20, 24, 30];

  static const List<MapEntry<String, String>> _subModes = [
    MapEntry('wrap', 'Xuống dòng'),
    MapEntry('typewriter', 'Gõ chữ'),
    MapEntry('scroll_circular', 'Chạy ngang'),
    MapEntry('dot', 'Cắt gọn'),
  ];

  static const List<MapEntry<String, Color>> _subColors = [
    MapEntry('#FFFFFF', Color(0xFFFFFFFF)),
    MapEntry('#FFD166', Color(0xFFFFD166)),
    MapEntry('#35DCFF', Color(0xFF35DCFF)),
    MapEntry('#A8FF78', Color(0xFFA8FF78)),
    MapEntry('#FF75B5', Color(0xFFFF75B5)),
  ];

  bool _eyeBusy = false;
  String _selectedEye = 'emo_classic';
  bool _changingPack = false;
  bool _syncingSfx = false;
  bool _sfxCancelRequested = false;
  AudioSyncProgress? _sfxProgress;

  Future<void> _syncSfxPackOta() async {
    final deviceId = ref.read(deviceControllerProvider).activeDeviceId;
    if (_syncingSfx || deviceId == null) return;
    setState(() {
      _syncingSfx = true;
      _sfxCancelRequested = false;
      _sfxProgress = null;
    });
    try {
      final service = AudioOtaSyncService(
        dio: ref.read(apiClientProvider).raw,
        sendRpc: (cmd, {params, timeout}) => ref
            .read(deviceControllerProvider.notifier)
            .sendRpc(cmd, params: params ?? const {}, timeout: timeout),
      );
      final summary = await service.syncGroups(
        deviceId: deviceId,
        groups: const ['nemo_cyber_future'],
        bundleKey: 'nemo_cyber_future',
        activatePack: 'nemo_cyber_future',
        isCancelled: () => _sfxCancelRequested || !mounted,
        onProgress: (p) {
          if (mounted) setState(() => _sfxProgress = p);
        },
      );
      if (mounted) {
        await ref.read(deviceControllerProvider.notifier).refreshStatus();
        if (!mounted) return;
        final msg = _sfxCancelRequested
            ? 'Đã dừng đồng bộ (${summary.done}/${summary.total}). Bấm lại để tiếp tục.'
            : summary.failed == 0
                ? 'Đã đồng bộ ${summary.synced} SFX Tương lai (${summary.skipped} đã có) và kích hoạt!'
                : 'Đã đồng bộ ${summary.synced}/${summary.total}, lỗi ${summary.failed} file (bấm lại để tiếp tục)';
        ScaffoldMessenger.of(context)
          ..clearSnackBars()
          ..showSnackBar(SnackBar(content: Text(msg)));
      }
    } catch (e) {
      if (mounted) {
        ScaffoldMessenger.of(context)
          ..clearSnackBars()
          ..showSnackBar(SnackBar(content: Text('Lỗi đồng bộ SFX: $e')));
      }
    } finally {
      if (mounted) setState(() => _syncingSfx = false);
    }
  }

  String _selectedDance = 'auto';
  double _volumePct = 75;
  double _danceIntensity = 80;
  bool _danceEnabled = true;
  bool _subtitlesEnabled = true;
  bool _translateToVi = true;
  int _subFontSize = 20;
  String _subTextColorHex = '#FFFFFF';
  String _subDisplayMode = 'wrap';
  double _subBgOpacity = 170;
  double _subAutoHideSec = 5;

  bool _islandEnabled = true;
  String _islandStyle = 'white';
  String _islandSize = 'normal';
  bool _islandMusicEnabled = true;
  double _islandDurationSec = 5.0;
  bool _remoteLoaded = false;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (!mounted) return;
      final telemetry = ref.read(deviceControllerProvider).telemetry;
      final theme = telemetry['theme'] ?? telemetry['eye_theme'];
      if (theme is String && NemoTheme.eyeThemeLabels.containsKey(theme)) {
        setState(() => _selectedEye = theme);
      }
      _loadRemoteConfigs();
    });
  }

  Future<void> _loadRemoteConfigs({bool force = false}) async {
    if (!mounted) return;
    if (_remoteLoaded && !force) return;
    if (!ref.read(deviceControllerProvider).ready) return;
    _remoteLoaded = true;
    try {
      final reply = await ref
          .read(deviceControllerProvider.notifier)
          .sendRpc('island_config', params: {'action': 'get'});
      final data = reply['data'];
      if (mounted && data is Map) {
        setState(() {
          if (data['enabled'] is bool) _islandEnabled = data['enabled'] as bool;
          if (data['style'] is String) _islandStyle = data['style'] as String;
          if (data['size'] is String) _islandSize = data['size'] as String;
          if (data['music_island'] is bool)
            _islandMusicEnabled = data['music_island'] as bool;
          if (data['duration_ms'] is num) {
            _islandDurationSec =
                ((data['duration_ms'] as num).toDouble() / 1000.0)
                    .clamp(3.0, 10.0);
          }
        });
      }
    } catch (_) {
      // Keep local defaults if older firmware doesn't implement island_config yet.
    }
    try {
      final subReply = await ref
          .read(deviceControllerProvider.notifier)
          .sendRpc('subtitle_config', params: {'action': 'get'});
      final data = subReply['data'];
      if (mounted && data is Map) {
        setState(() {
          if (data['enabled'] is bool)
            _subtitlesEnabled = data['enabled'] as bool;
          if (data['translate_to_vi'] is bool)
            _translateToVi = data['translate_to_vi'] as bool;
          if (data['font_size'] is num) {
            final target = (data['font_size'] as num).toInt();
            _subFontSize = _subFontSizes.reduce(
              (a, b) => (a - target).abs() <= (b - target).abs() ? a : b,
            );
          }
          if (data['text_color'] is String) {
            final upper = (data['text_color'] as String).toUpperCase();
            if (_subColors.any((c) => c.key == upper)) {
              _subTextColorHex = upper;
            }
          }
          if (data['display_mode'] is String) {
            final m = data['display_mode'] as String;
            if (_subModes.any((e) => e.key == m)) {
              _subDisplayMode = m;
            } else if (m == 'scroll') {
              _subDisplayMode = 'scroll_circular';
            }
          }
          if (data['bg_opacity'] is num) {
            _subBgOpacity =
                (data['bg_opacity'] as num).toDouble().clamp(0.0, 255.0);
          }
          if (data['auto_hide_ms'] is num) {
            _subAutoHideSec =
                ((data['auto_hide_ms'] as num).toDouble() / 1000.0)
                    .clamp(2.0, 10.0);
          }
        });
      }
    } catch (_) {
      // Keep local defaults when offline.
    }
  }

  Future<void> _saveSubtitleConfig(String okLabel) async {
    await _send(
      'subtitle_config',
      {
        'action': 'set',
        'enabled': _subtitlesEnabled,
        'translate_to_vi': _translateToVi,
        'font_size': _subFontSize,
        'text_color': _subTextColorHex,
        'display_mode': _subDisplayMode,
        'bg_opacity': _subBgOpacity.round(),
        'auto_hide_ms': (_subAutoHideSec * 1000).round(),
      },
      okLabel,
    );
  }

  Future<void> _saveIslandConfig(String okLabel) async {
    await _send(
      'island_config',
      {
        'action': 'set',
        'enabled': _islandEnabled,
        'style': _islandStyle,
        'size': _islandSize,
        'music_island': _islandMusicEnabled,
        'duration_ms': (_islandDurationSec * 1000).round(),
      },
      okLabel,
    );
  }

  Future<void> _send(
      String cmd, Map<String, dynamic> params, String okLabel) async {
    try {
      final reply = await ref
          .read(deviceControllerProvider.notifier)
          .sendRpc(cmd, params: params);
      if (reply['ok'] != true ||
          (reply['data'] is Map && reply['data']['persisted'] == false)) {
        throw StateError('Không lưu được cài đặt');
      }
      if (mounted) {
        ScaffoldMessenger.of(context)
          ..clearSnackBars()
          ..showSnackBar(SnackBar(
              content: Text(okLabel), duration: const Duration(seconds: 2)));
      }
    } catch (_) {
      if (mounted) {
        ScaffoldMessenger.of(context)
          ..clearSnackBars()
          ..showSnackBar(
            const SnackBar(content: Text('Không xác nhận được thay đổi')),
          );
      }
    }
  }

  Color get _subColorValue => _subColors
      .firstWhere((c) => c.key == _subTextColorHex,
          orElse: () => _subColors.first)
      .value;

  @override
  Widget build(BuildContext context) {
    final device = ref.watch(deviceControllerProvider);
    ref.listen<bool>(
      deviceControllerProvider.select((s) => s.ready),
      (prev, next) {
        if (next && !_remoteLoaded) {
          _loadRemoteConfigs();
        }
      },
    );
    final wsConnected = device.ready;
    final reportedPack =
        device.telemetry['pack'] ?? device.telemetry['sd_pack'];
    final selectedPack = _soundPacks.any((p) => p.key == reportedPack)
        ? reportedPack as String
        : null;
    final activeTheme = NemoTheme.eyeThemeByKey(_selectedEye);

    return ListView(
      padding: const EdgeInsets.fromLTRB(16, 12, 16, 24),
      children: [
        // 1. Đôi mắt
        Card(
          child: Padding(
            padding: const EdgeInsets.all(16),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                const Text('Đôi mắt',
                    style: TextStyle(
                        fontSize: 17,
                        fontWeight: FontWeight.w700,
                        color: NemoTheme.ink)),
                const SizedBox(height: 12),
                Center(
                  child: DeskbotAmoledPreview(
                    theme: activeTheme,
                    showSubtitle: _subtitlesEnabled,
                    subtitleText: _translateToVi
                        ? 'Xin chào! Mình là Nemo đây'
                        : 'Hello! I am Nemo',
                    subtitleFontSize: _subFontSize,
                    subtitleColor: _subColorValue,
                    subtitleBgOpacity: _subBgOpacity.round(),
                  ),
                ),
                const SizedBox(height: 14),
                GridView.builder(
                  shrinkWrap: true,
                  physics: const NeverScrollableScrollPhysics(),
                  itemCount: NemoTheme.eyeThemes.length,
                  gridDelegate: const SliverGridDelegateWithFixedCrossAxisCount(
                    crossAxisCount: 4,
                    mainAxisSpacing: 8,
                    crossAxisSpacing: 8,
                    childAspectRatio: 0.96,
                  ),
                  itemBuilder: (_, idx) {
                    final spec = NemoTheme.eyeThemes[idx];
                    final selected = _selectedEye == spec.key;
                    return InkWell(
                      borderRadius: BorderRadius.circular(14),
                      onTap: !wsConnected || _eyeBusy
                          ? null
                          : () async {
                              final previous = _selectedEye;
                              setState(() {
                                _selectedEye = spec.key;
                                _eyeBusy = true;
                              });
                              final messenger = ScaffoldMessenger.of(context);
                              messenger.clearSnackBars();
                              try {
                                final reply = await ref
                                    .read(deviceControllerProvider.notifier)
                                    .sendRpc('set_eye_theme',
                                        params: {'theme': spec.key});
                                final data = reply['data'];
                                if (reply['ok'] != true ||
                                    data is! Map ||
                                    data['theme'] != spec.key ||
                                    data['persisted'] != true) {
                                  throw StateError('Unconfirmed');
                                }
                                if (mounted) {
                                  messenger.showSnackBar(SnackBar(
                                      content:
                                          Text('Đã đổi màu mắt: ${spec.label}'),
                                      duration: const Duration(seconds: 2)));
                                }
                              } catch (_) {
                                if (mounted) {
                                  setState(() => _selectedEye = previous);
                                  messenger.showSnackBar(const SnackBar(
                                      content:
                                          Text('Chưa xác nhận đổi màu mắt')));
                                }
                              } finally {
                                if (mounted) setState(() => _eyeBusy = false);
                              }
                            },
                      child: Container(
                        padding: const EdgeInsets.all(6),
                        decoration: BoxDecoration(
                          color: selected
                              ? NemoTheme.accentSoft
                              : NemoTheme.canvas,
                          borderRadius: BorderRadius.circular(14),
                          border: Border.all(
                            color: selected
                                ? const Color(0xFFB43A00)
                                : NemoTheme.border,
                            width: selected ? 1.7 : 1,
                          ),
                        ),
                        child: Column(
                          mainAxisAlignment: MainAxisAlignment.center,
                          children: [
                            Expanded(
                              child: Container(
                                width: double.infinity,
                                decoration: BoxDecoration(
                                  color: Colors.black,
                                  borderRadius: BorderRadius.circular(9),
                                ),
                                child: CustomPaint(
                                  painter: _EyePairPainter(
                                    theme: spec,
                                    blinkProgress: 0.0,
                                    isThumbnail: true,
                                  ),
                                ),
                              ),
                            ),
                            const SizedBox(height: 5),
                            Text(
                              spec.label,
                              maxLines: 1,
                              softWrap: false,
                              style: TextStyle(
                                fontSize: 10.5,
                                fontWeight: selected
                                    ? FontWeight.w700
                                    : FontWeight.w600,
                                color: selected
                                    ? NemoTheme.accentDeep
                                    : NemoTheme.ink,
                              ),
                            ),
                          ],
                        ),
                      ),
                    );
                  },
                ),
              ],
            ),
          ),
        ),
        const SizedBox(height: 12),

        // 2. Trợ lý giọng nói Nemo
        if (device.activeDeviceId != null &&
            device.activeDeviceId!.isNotEmpty) ...[
          VoiceStudioPanel(
            key: ValueKey((
              ref.watch(authControllerProvider).user?.id,
              device.activeDeviceId
            )),
            deviceId: device.activeDeviceId!,
            api: VoiceStudioApi(ref.read(apiClientProvider)),
            ws: ref.watch(wsClientProvider),
            online: device.ready,
          ),
          const SizedBox(height: 12),
          Card(
            clipBehavior: Clip.antiAlias,
            child: ExpansionTileTheme(
              data: NemoTheme.customizeAccordion,
              child: ExpansionTile(
                tilePadding: const EdgeInsets.symmetric(horizontal: 16),
                title: const Text('Cách Nemo trò chuyện',
                    style: TextStyle(
                      fontSize: 13.5,
                      fontWeight: FontWeight.w600,
                      color: NemoTheme.accentDeep,
                    )),
                subtitle: const Text('Vai trò, ngôn ngữ và luyện tiếng Anh',
                    style: TextStyle(fontSize: 12, color: NemoTheme.inkMuted)),
                children: [
                  CardTheme(
                    data: const CardThemeData(
                      margin: EdgeInsets.zero,
                      shape: RoundedRectangleBorder(),
                      color: Colors.transparent,
                      surfaceTintColor: Colors.transparent,
                      elevation: 0,
                    ),
                    child: VoiceAssistantCard(
                      key: ValueKey('voice_${device.activeDeviceId}'),
                      deviceId: device.activeDeviceId!,
                      online: wsConnected,
                      api: ref.read(apiClientProvider),
                      showPreview: false,
                    ),
                  ),
                ],
              ),
            ),
          ),
          const SizedBox(height: 12),
        ],

        // 3. Hiển thị (Dynamic Island + Phụ đề + Lời bài hát)
        Card(
          child: Padding(
            padding: const EdgeInsets.fromLTRB(16, 16, 16, 6),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                const Text('Hiển thị trên màn hình',
                    style: TextStyle(
                        fontSize: 17,
                        fontWeight: FontWeight.w700,
                        color: NemoTheme.ink)),
                const SizedBox(height: 4),
                Row(
                  children: [
                    Expanded(
                      child: SwitchListTile(
                        contentPadding: EdgeInsets.zero,
                        title: const Text('Dynamic Island',
                            style: TextStyle(fontWeight: FontWeight.w600)),
                        value: _islandEnabled,
                        onChanged: (v) {
                          setState(() => _islandEnabled = v);
                          _saveIslandConfig(v
                              ? 'Đã bật Dynamic Island'
                              : 'Đã tắt Dynamic Island');
                        },
                      ),
                    ),
                    TextButton(
                      onPressed: wsConnected
                          ? () => _send(
                                'island_config',
                                {
                                  'action': 'preview',
                                  'app': 'messenger',
                                  'text': 'Xin chào từ Dynamic Island!',
                                },
                                'Đã gửi xem thử lên Deskbot',
                              )
                          : null,
                      child: const Text('Thử'),
                    ),
                  ],
                ),
                Row(
                  children: [
                    Expanded(
                      child: SwitchListTile(
                        contentPadding: EdgeInsets.zero,
                        title: const Text('Phụ đề hội thoại',
                            style: TextStyle(fontWeight: FontWeight.w600)),
                        value: _subtitlesEnabled,
                        onChanged: (v) {
                          setState(() => _subtitlesEnabled = v);
                          _saveSubtitleConfig(
                              v ? 'Đã bật phụ đề' : 'Đã tắt phụ đề');
                        },
                      ),
                    ),
                    TextButton(
                      onPressed: wsConnected
                          ? () => _send(
                                'subtitle_config',
                                {
                                  'action': 'preview',
                                  'text': _translateToVi
                                      ? 'Xin chào! Mình là Nemo đây'
                                      : 'Hello! I am Deskbot Nemo',
                                  'duration_ms':
                                      (_subAutoHideSec * 1000).round(),
                                },
                                'Đã gửi xem thử phụ đề',
                              )
                          : null,
                      child: const Text('Thử'),
                    ),
                  ],
                ),
                ExpansionTile(
                  tilePadding: EdgeInsets.zero,
                  childrenPadding: const EdgeInsets.only(bottom: 12),
                  shape: const Border(),
                  collapsedShape: const Border(),
                  title: const Text(
                    'Tùy chỉnh chi tiết',
                    style: TextStyle(
                        fontSize: 13.5,
                        fontWeight: FontWeight.w600,
                        color: NemoTheme.accentDeep),
                  ),
                  children: [
                    const Align(
                      alignment: Alignment.centerLeft,
                      child: Text('Dynamic Island',
                          style: TextStyle(
                              fontSize: 13,
                              fontWeight: FontWeight.w700,
                              color: NemoTheme.inkMuted)),
                    ),
                    const SizedBox(height: 8),
                    SizedBox(
                      width: double.infinity,
                      child: SegmentedButton<String>(
                        segments: const [
                          ButtonSegment(value: 'white', label: Text('Trắng')),
                          ButtonSegment(value: 'gray', label: Text('Xám')),
                          ButtonSegment(value: 'dark', label: Text('Đen')),
                        ],
                        selected: {_islandStyle},
                        onSelectionChanged: (s) {
                          setState(() => _islandStyle = s.first);
                          _saveIslandConfig('Đã đổi màu Dynamic Island');
                        },
                      ),
                    ),
                    const SizedBox(height: 8),
                    SizedBox(
                      width: double.infinity,
                      child: SegmentedButton<String>(
                        segments: const [
                          ButtonSegment(value: 'compact', label: Text('Gọn')),
                          ButtonSegment(value: 'normal', label: Text('Chuẩn')),
                          ButtonSegment(value: 'large', label: Text('Rộng')),
                        ],
                        selected: {_islandSize},
                        onSelectionChanged: (s) {
                          setState(() => _islandSize = s.first);
                          _saveIslandConfig('Đã đổi cỡ Dynamic Island');
                        },
                      ),
                    ),
                    SwitchListTile(
                      contentPadding: EdgeInsets.zero,
                      title: const Text('Thu nhỏ trình phát nhạc',
                          style: TextStyle(fontWeight: FontWeight.w600)),
                      value: _islandMusicEnabled,
                      onChanged: (v) {
                        setState(() => _islandMusicEnabled = v);
                        _saveIslandConfig(v
                            ? 'Đã bật Dynamic Island Music'
                            : 'Đã tắt Dynamic Island Music');
                      },
                    ),
                    Row(
                      mainAxisAlignment: MainAxisAlignment.spaceBetween,
                      children: [
                        const Text('Tự ẩn thông báo'),
                        Text('${_islandDurationSec.round()}s',
                            style: NemoTheme.monoStyle(
                                color: NemoTheme.accentDeep)),
                      ],
                    ),
                    Slider(
                      value: _islandDurationSec,
                      min: 3,
                      max: 10,
                      divisions: 7,
                      onChanged: (v) => setState(() => _islandDurationSec = v),
                      onChangeEnd: (_) => _saveIslandConfig(
                          'Đã lưu ${_islandDurationSec.round()}s'),
                    ),
                    const Divider(height: 20),
                    const Align(
                      alignment: Alignment.centerLeft,
                      child: Text('Phụ đề hội thoại',
                          style: TextStyle(
                              fontSize: 13,
                              fontWeight: FontWeight.w700,
                              color: NemoTheme.inkMuted)),
                    ),
                    SwitchListTile(
                      contentPadding: EdgeInsets.zero,
                      title: const Text('Dịch sang tiếng Việt',
                          style: TextStyle(fontWeight: FontWeight.w600)),
                      value: _translateToVi,
                      onChanged: (v) {
                        setState(() => _translateToVi = v);
                        _saveSubtitleConfig('Đã cập nhật ngôn ngữ phụ đề');
                      },
                    ),
                    SizedBox(
                      width: double.infinity,
                      child: SegmentedButton<int>(
                        segments: const [
                          ButtonSegment(value: 16, label: Text('Nhỏ')),
                          ButtonSegment(value: 20, label: Text('Vừa')),
                          ButtonSegment(value: 24, label: Text('Lớn')),
                          ButtonSegment(value: 30, label: Text('Rất lớn')),
                        ],
                        selected: {_subFontSize},
                        onSelectionChanged: (s) {
                          setState(() => _subFontSize = s.first);
                          _saveSubtitleConfig('Đã đổi cỡ chữ phụ đề');
                        },
                      ),
                    ),
                    const SizedBox(height: 10),
                    Wrap(
                      spacing: 6,
                      runSpacing: 6,
                      children: _subModes.map((m) {
                        return ChoiceChip(
                          label: Text(m.value),
                          visualDensity: VisualDensity.compact,
                          selected: _subDisplayMode == m.key,
                          onSelected: (v) {
                            if (!v) return;
                            setState(() => _subDisplayMode = m.key);
                            _saveSubtitleConfig('Đã đổi kiểu phụ đề');
                          },
                        );
                      }).toList(),
                    ),
                    const SizedBox(height: 10),
                    Row(
                      children: _subColors.map((entry) {
                        final selected = _subTextColorHex == entry.key;
                        return Padding(
                          padding: const EdgeInsets.only(right: 10),
                          child: InkWell(
                            borderRadius: BorderRadius.circular(999),
                            onTap: () {
                              setState(() => _subTextColorHex = entry.key);
                              _saveSubtitleConfig('Đã đổi màu chữ');
                            },
                            child: Container(
                              width: 28,
                              height: 28,
                              decoration: BoxDecoration(
                                color: entry.value,
                                shape: BoxShape.circle,
                                border: Border.all(
                                  color: selected
                                      ? NemoTheme.accent
                                      : const Color(0xFFD4D4D8),
                                  width: selected ? 2.5 : 1.2,
                                ),
                              ),
                            ),
                          ),
                        );
                      }).toList(),
                    ),
                    const SizedBox(height: 10),
                    Row(
                      mainAxisAlignment: MainAxisAlignment.spaceBetween,
                      children: [
                        const Text('Độ đậm nền'),
                        Text('${((_subBgOpacity / 255) * 100).round()}%',
                            style: NemoTheme.monoStyle(
                                color: NemoTheme.accentDeep)),
                      ],
                    ),
                    Slider(
                      value: _subBgOpacity,
                      min: 0,
                      max: 255,
                      divisions: 10,
                      onChanged: (v) => setState(() => _subBgOpacity = v),
                      onChangeEnd: (_) =>
                          _saveSubtitleConfig('Đã lưu độ đậm nền'),
                    ),
                    Row(
                      mainAxisAlignment: MainAxisAlignment.spaceBetween,
                      children: [
                        const Text('Tự ẩn phụ đề'),
                        Text('${_subAutoHideSec.round()}s',
                            style: NemoTheme.monoStyle(
                                color: NemoTheme.accentDeep)),
                      ],
                    ),
                    Slider(
                      value: _subAutoHideSec,
                      min: 2,
                      max: 10,
                      divisions: 8,
                      onChanged: (v) => setState(() => _subAutoHideSec = v),
                      onChangeEnd: (_) =>
                          _saveSubtitleConfig('Đã lưu thời gian tự ẩn'),
                    ),
                    if (wsConnected && device.activeDeviceId != null) ...[
                      const Divider(height: 20),
                      LyricsPanel(
                        key: ValueKey(device.activeDeviceId),
                        deviceId: device.activeDeviceId!,
                      ),
                    ],
                  ],
                ),
              ],
            ),
          ),
        ),
        const SizedBox(height: 12),

        // 4. Âm thanh & Chuyển động
        Card(
          child: Padding(
            padding: const EdgeInsets.all(16),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                const Text('Âm thanh & Chuyển động',
                    style: TextStyle(
                        fontSize: 17,
                        fontWeight: FontWeight.w700,
                        color: NemoTheme.ink)),
                const SizedBox(height: 12),
                Row(
                  mainAxisAlignment: MainAxisAlignment.spaceBetween,
                  children: [
                    const Text('Âm lượng loa',
                        style: TextStyle(fontWeight: FontWeight.w600)),
                    Text('${_volumePct.round()}%',
                        style:
                            NemoTheme.monoStyle(color: NemoTheme.accentDeep)),
                  ],
                ),
                Slider(
                  value: _volumePct,
                  min: 0,
                  max: 100,
                  divisions: 20,
                  onChanged: (v) => setState(() => _volumePct = v),
                  onChangeEnd: (v) => _send(
                    'set_audio_config',
                    {'volume_pct': v.round()},
                    'Đã đặt âm lượng ${v.round()}%',
                  ),
                ),
                const SizedBox(height: 4),
                DropdownButtonFormField<String>(
                  key: ValueKey((selectedPack, _changingPack)),
                  initialValue: selectedPack,
                  decoration: const InputDecoration(
                    labelText: 'Hiệu ứng âm thanh',
                    isDense: true,
                    prefixIcon: Icon(CupertinoIcons.speaker_2, size: 19),
                  ),
                  items: _soundPacks
                      .map((p) =>
                          DropdownMenuItem(value: p.key, child: Text(p.value)))
                      .toList(),
                  onChanged: !wsConnected || _changingPack
                      ? null
                      : (v) async {
                          if (v == null || v == selectedPack) return;
                          setState(() => _changingPack = true);
                          final controller =
                              ref.read(deviceControllerProvider.notifier);
                          final target = device.activeDeviceId;
                          try {
                            final reply = await controller
                                .sendRpc('set_sound_pack', params: {'pack': v});
                            if (reply['ok'] != true ||
                                reply['data'] is! Map ||
                                reply['data']['pack'] != v) {
                              throw StateError(
                                  'Gói âm thanh chưa được xác nhận');
                            }
                            if (mounted) {
                              ScaffoldMessenger.of(context).showSnackBar(SnackBar(
                                  content: Text(
                                      'Đã đổi hiệu ứng: ${_soundPacks.firstWhere((p) => p.key == v).value}')));
                            }
                          } catch (_) {
                            if (mounted) {
                              ScaffoldMessenger.of(context).showSnackBar(
                                  const SnackBar(
                                      content: Text(
                                          'Không xác nhận được thay đổi')));
                            }
                          } finally {
                            if (mounted &&
                                ref
                                        .read(deviceControllerProvider)
                                        .activeDeviceId ==
                                    target) {
                              await controller.refreshStatus();
                            }
                            if (mounted) setState(() => _changingPack = false);
                          }
                        },
                ),
                const SizedBox(height: 8),
                if (_syncingSfx && _sfxProgress != null) ...[
                  LinearProgressIndicator(
                    value:
                        _sfxProgress!.total > 0 ? _sfxProgress!.fraction : null,
                  ),
                  const SizedBox(height: 4),
                  Row(
                    children: [
                      Expanded(
                        child: Text(
                          '${_sfxProgress!.done}/${_sfxProgress!.total} · ${_sfxProgress!.currentLabel}',
                          maxLines: 1,
                          overflow: TextOverflow.ellipsis,
                          style: const TextStyle(
                            fontSize: 12,
                            color: NemoTheme.inkMuted,
                          ),
                        ),
                      ),
                      TextButton(
                        onPressed: () =>
                            setState(() => _sfxCancelRequested = true),
                        child: const Text('Dừng'),
                      ),
                    ],
                  ),
                ] else
                  SizedBox(
                    width: double.infinity,
                    child: OutlinedButton.icon(
                      onPressed:
                          wsConnected && !_syncingSfx ? _syncSfxPackOta : null,
                      icon: const Icon(CupertinoIcons.cloud_download, size: 18),
                      label: const Text('Đồng bộ gói SFX Tương lai (OTA)'),
                    ),
                  ),
                const Divider(height: 22),
                SwitchListTile(
                  contentPadding: EdgeInsets.zero,
                  title: const Text('Nhảy theo nhạc',
                      style: TextStyle(fontWeight: FontWeight.w600)),
                  value: _danceEnabled,
                  onChanged: (v) {
                    setState(() => _danceEnabled = v);
                    _send(
                      'set_dance_mode',
                      {
                        'enabled': v,
                        'style': _selectedDance,
                        'dance_intensity_pct': _danceIntensity.round(),
                      },
                      v ? 'Đã bật nhảy theo nhạc' : 'Đã tắt nhảy theo nhạc',
                    );
                  },
                ),
                if (_danceEnabled) ...[
                  const SizedBox(height: 6),
                  DropdownButtonFormField<String>(
                    initialValue: _selectedDance,
                    decoration: const InputDecoration(
                      labelText: 'Điệu nhảy',
                      isDense: true,
                      prefixIcon: Icon(CupertinoIcons.music_note_2, size: 19),
                    ),
                    items: _danceStyles
                        .map((s) => DropdownMenuItem(
                            value: s.key, child: Text(s.value)))
                        .toList(),
                    onChanged: (v) {
                      if (v == null) return;
                      final label =
                          _danceStyles.firstWhere((e) => e.key == v).value;
                      setState(() => _selectedDance = v);
                      _send(
                        'set_dance_mode',
                        {
                          'enabled': _danceEnabled,
                          'style': v,
                          'dance_intensity_pct': _danceIntensity.round(),
                        },
                        'Đã đổi điệu nhảy: $label',
                      );
                    },
                  ),
                  const SizedBox(height: 8),
                  Row(
                    mainAxisAlignment: MainAxisAlignment.spaceBetween,
                    children: [
                      const Text('Độ sôi động'),
                      Text('${_danceIntensity.round()}%',
                          style:
                              NemoTheme.monoStyle(color: NemoTheme.accentDeep)),
                    ],
                  ),
                  Slider(
                    value: _danceIntensity,
                    min: 0,
                    max: 100,
                    divisions: 10,
                    onChanged: (v) => setState(() => _danceIntensity = v),
                    onChangeEnd: (v) => _send(
                      'set_dance_mode',
                      {
                        'enabled': _danceEnabled,
                        'style': _selectedDance,
                        'dance_intensity_pct': v.round(),
                      },
                      'Đã lưu độ sôi động ${v.round()}%',
                    ),
                  ),
                ],
              ],
            ),
          ),
        ),
        const SizedBox(height: 12),

        // 5. Bảo trì & Hiệu chuẩn (thu gọn mặc định)
        Card(
          child: ExpansionTile(
            tilePadding: const EdgeInsets.symmetric(horizontal: 16),
            childrenPadding: const EdgeInsets.fromLTRB(4, 0, 4, 4),
            shape: const Border(),
            collapsedShape: const Border(),
            leading:
                const Icon(CupertinoIcons.wrench, color: NemoTheme.inkMuted),
            title: const Text('Bảo trì & Hiệu chuẩn',
                style: TextStyle(fontWeight: FontWeight.w700, fontSize: 15)),
            subtitle: const Text('Hiệu chuẩn IMU và kiểm tra servo',
                style: TextStyle(fontSize: 12, color: NemoTheme.inkMuted)),
            children: [
              CalibrationCard(
                key: ValueKey(device.activeDeviceId),
                connected: wsConnected,
                send: (params) => ref
                    .read(deviceControllerProvider.notifier)
                    .sendRpc('auto_calibration', params: params),
              ),
            ],
          ),
        ),
      ],
    );
  }
}

/// True-to-hardware 466x466 round AMOLED preview matching `deskbot_eyes.cpp` & `deskbot_subtitle.cc`.
class DeskbotAmoledPreview extends StatefulWidget {
  const DeskbotAmoledPreview({
    super.key,
    required this.theme,
    required this.showSubtitle,
    required this.subtitleText,
    this.subtitleFontSize = 20,
    this.subtitleColor = Colors.white,
    this.subtitleBgOpacity = 170,
  });

  final EyeThemeSpec theme;
  final bool showSubtitle;
  final String subtitleText;
  final int subtitleFontSize;
  final Color subtitleColor;
  final int subtitleBgOpacity;

  @override
  State<DeskbotAmoledPreview> createState() => _DeskbotAmoledPreviewState();
}

class _DeskbotAmoledPreviewState extends State<DeskbotAmoledPreview>
    with SingleTickerProviderStateMixin {
  late final AnimationController _blinkCtrl;
  Timer? _blinkTimer;

  @override
  void initState() {
    super.initState();
    _blinkCtrl = AnimationController(
      vsync: this,
      duration: const Duration(milliseconds: 220),
    );
    _blinkTimer = Timer.periodic(const Duration(milliseconds: 3600), (_) {
      if (!mounted) return;
      _blinkCtrl.forward(from: 0).then((_) {
        if (mounted) _blinkCtrl.reverse();
      });
    });
  }

  @override
  void dispose() {
    _blinkTimer?.cancel();
    _blinkCtrl.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    const double diameter = 176.0;
    return Container(
      width: diameter,
      height: diameter,
      decoration: BoxDecoration(
        shape: BoxShape.circle,
        color: Colors.black,
        border: Border.all(color: const Color(0xFF27272A), width: 4.5),
        boxShadow: [
          BoxShadow(
            color: widget.theme.glow.withValues(alpha: 0.22),
            blurRadius: 28,
            spreadRadius: 1,
          ),
          const BoxShadow(
            color: Color(0x44000000),
            blurRadius: 18,
            offset: Offset(0, 8),
          ),
        ],
      ),
      child: ClipOval(
        child: Stack(
          alignment: Alignment.center,
          children: [
            Positioned.fill(
              child: AnimatedBuilder(
                animation: _blinkCtrl,
                builder: (_, __) => CustomPaint(
                  painter: _EyePairPainter(
                    theme: widget.theme,
                    blinkProgress: _blinkCtrl.value,
                    isThumbnail: false,
                  ),
                ),
              ),
            ),
            if (widget.showSubtitle)
              Positioned(
                bottom: diameter * (32 / 466),
                child: ConstrainedBox(
                  constraints:
                      const BoxConstraints(maxWidth: diameter * (286 / 466)),
                  child: Container(
                    padding: const EdgeInsets.symmetric(
                      horizontal: 10 * (diameter / 466),
                      vertical: 6 * (diameter / 466),
                    ),
                    decoration: BoxDecoration(
                      color: Colors.black
                          .withAlpha(widget.subtitleBgOpacity.clamp(0, 255)),
                      borderRadius:
                          BorderRadius.circular(18 * (diameter / 466)),
                    ),
                    child: Text(
                      widget.subtitleText,
                      maxLines: 2,
                      overflow: TextOverflow.ellipsis,
                      textAlign: TextAlign.center,
                      style: TextStyle(
                        color: widget.subtitleColor,
                        fontSize: (widget.subtitleFontSize * (diameter / 466))
                            .clamp(7.5, 16.0),
                        height: 1.22,
                        fontWeight: FontWeight.w500,
                      ),
                    ),
                  ),
                ),
              ),
          ],
        ),
      ),
    );
  }
}

class _EyePairPainter extends CustomPainter {
  const _EyePairPainter({
    required this.theme,
    required this.blinkProgress,
    required this.isThumbnail,
  });

  final EyeThemeSpec theme;
  final double blinkProgress;
  final bool isThumbnail;

  @override
  void paint(Canvas canvas, Size size) {
    final double w;
    final double h;
    final double spacing;
    final double radius;

    if (isThumbnail) {
      h = size.height * 0.56;
      w = h * (86.0 / 122.0);
      spacing = w * 0.90;
      radius = (w * (38.0 / 86.0)) * theme.cornerScale;
    } else {
      final scale = size.width / 466.0;
      w = 86.0 * scale;
      h = 122.0 * scale * (1.0 - 0.88 * blinkProgress);
      spacing = 78.0 * scale;
      radius = (38.0 * scale) * theme.cornerScale;
    }

    final clampedRadius = radius.clamp(2.0, (w < h ? w : h) * 0.5);
    final cx = size.width * 0.5;
    final cy = size.height * (isThumbnail ? 0.5 : 0.47);

    final leftRect = RRect.fromRectAndRadius(
      Rect.fromCenter(center: Offset(cx - spacing, cy), width: w, height: h),
      Radius.circular(clampedRadius),
    );
    final rightRect = RRect.fromRectAndRadius(
      Rect.fromCenter(center: Offset(cx + spacing, cy), width: w, height: h),
      Radius.circular(clampedRadius),
    );

    // Subtle AMOLED outer phosphor bloom
    final glowPaint = Paint()
      ..color = theme.glow.withValues(alpha: isThumbnail ? 0.35 : 0.48)
      ..maskFilter =
          MaskFilter.blur(BlurStyle.normal, isThumbnail ? 4.0 : 12.0);
    canvas.drawRRect(leftRect, glowPaint);
    canvas.drawRRect(rightRect, glowPaint);

    final eyePaint = Paint()..color = theme.primary;
    canvas.drawRRect(leftRect, eyePaint);
    canvas.drawRRect(rightRect, eyePaint);

    // Optional CRT scanline FX for `matrix_pixel` matching firmware `scanline_fx`
    if (theme.scanlineFx) {
      final scanPaint = Paint()
        ..color = Colors.black.withValues(alpha: 0.34)
        ..strokeWidth = isThumbnail ? 1.0 : 1.6;
      final step = isThumbnail ? 3.0 : 4.2;
      for (double y = cy - h * 0.5; y <= cy + h * 0.5; y += step) {
        canvas.drawLine(Offset(cx - spacing - w * 0.5, y),
            Offset(cx - spacing + w * 0.5, y), scanPaint);
        canvas.drawLine(Offset(cx + spacing - w * 0.5, y),
            Offset(cx + spacing + w * 0.5, y), scanPaint);
      }
    }
  }

  @override
  bool shouldRepaint(covariant _EyePairPainter oldDelegate) {
    return oldDelegate.theme.key != theme.key ||
        oldDelegate.blinkProgress != blinkProgress ||
        oldDelegate.isThumbnail != isThumbnail;
  }
}
