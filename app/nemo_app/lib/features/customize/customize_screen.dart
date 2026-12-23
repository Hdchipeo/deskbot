import 'dart:async';

import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';
import 'calibration_card.dart';
import 'lyrics_panel.dart';
import 'voice_assistant_card.dart';

class CustomizeScreen extends ConsumerStatefulWidget {
  const CustomizeScreen({super.key});

  @override
  ConsumerState<CustomizeScreen> createState() => _CustomizeScreenState();
}

class _CustomizeScreenState extends ConsumerState<CustomizeScreen> {
  static const List<MapEntry<String, String>> _soundPacks = [
    MapEntry('deskbot_core', 'Mặc định'),
    MapEntry('droid_sci_fi', 'Robot Sci-Fi'),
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
      padding: const EdgeInsets.all(16),
      children: [
        Card(
          child: Padding(
            padding: const EdgeInsets.all(18),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text('Màu sắc đôi mắt',
                    style: const TextStyle(
                        fontSize: 18,
                        fontWeight: FontWeight.w700,
                        color: NemoTheme.ink)),
                const SizedBox(height: 16),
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
                const SizedBox(height: 18),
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
                                    data['persisted'] != true)
                                  throw StateError('Unconfirmed');
                                if (mounted)
                                  messenger.showSnackBar(SnackBar(
                                      content:
                                          Text('Đã đổi màu mắt: ${spec.label}'),
                                      duration: const Duration(seconds: 2)));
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
                            const SizedBox(height: 6),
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
        if (device.activeDeviceId != null &&
            device.activeDeviceId!.isNotEmpty) ...[
          VoiceAssistantCard(
            key: ValueKey('voice_${device.activeDeviceId}'),
            deviceId: device.activeDeviceId!,
            online: wsConnected,
            api: ref.read(apiClientProvider),
          ),
          const SizedBox(height: 12),
        ],
        CalibrationCard(
          key: ValueKey(device.activeDeviceId),
          connected: wsConnected,
          send: (params) => ref
              .read(deviceControllerProvider.notifier)
              .sendRpc('auto_calibration', params: params),
        ),
        const SizedBox(height: 12),
        Card(
          child: Padding(
            padding: const EdgeInsets.all(18),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text('Dynamic Island',
                    style: const TextStyle(
                        fontSize: 18,
                        fontWeight: FontWeight.w700,
                        color: NemoTheme.ink)),
                const SizedBox(height: 12),
                Container(
                  width: double.infinity,
                  padding:
                      const EdgeInsets.symmetric(vertical: 16, horizontal: 14),
                  decoration: BoxDecoration(
                    color: Colors.black,
                    borderRadius: BorderRadius.circular(18),
                    border: Border.all(color: const Color(0xFF27272A)),
                  ),
                  child: Center(
                    child: AnimatedContainer(
                      duration: const Duration(milliseconds: 220),
                      curve: Curves.easeOutBack,
                      width: _islandSize == 'compact'
                          ? 190
                          : (_islandSize == 'large' ? 248 : 218),
                      padding: EdgeInsets.symmetric(
                        horizontal: _islandSize == 'compact' ? 10 : 12,
                        vertical: _islandSize == 'compact' ? 8 : 10,
                      ),
                      decoration: BoxDecoration(
                        color: _islandStyle == 'white'
                            ? const Color(0xFFF2F4F8)
                            : (_islandStyle == 'gray'
                                ? const Color(0xFF363B46)
                                : const Color(0xFF14171F)),
                        borderRadius: BorderRadius.circular(999),
                        border: Border.all(
                          color: Colors.white.withValues(
                            alpha: _islandStyle == 'white' ? 0.5 : 0.25,
                          ),
                        ),
                      ),
                      child: Row(
                        children: [
                          Container(
                            width: _islandSize == 'compact' ? 26 : 30,
                            height: _islandSize == 'compact' ? 26 : 30,
                            decoration: const BoxDecoration(
                              color: Color(0xFF0084FF),
                              shape: BoxShape.circle,
                            ),
                            child: const Icon(
                              CupertinoIcons.chat_bubble_fill,
                              size: 14,
                              color: Colors.white,
                            ),
                          ),
                          const SizedBox(width: 10),
                          Expanded(
                            child: Text(
                              'Có người vừa bình luận bài viết ...',
                              maxLines: 2,
                              overflow: TextOverflow.ellipsis,
                              style: TextStyle(
                                fontSize: 12.5,
                                fontWeight: FontWeight.w600,
                                height: 1.25,
                                color: _islandStyle == 'white'
                                    ? const Color(0xFF111318)
                                    : Colors.white,
                              ),
                            ),
                          ),
                        ],
                      ),
                    ),
                  ),
                ),
                const SizedBox(height: 8),
                SwitchListTile(
                  contentPadding: EdgeInsets.zero,
                  title: const Text('Bật Dynamic Island thông báo',
                      style: TextStyle(fontWeight: FontWeight.w600)),
                  value: _islandEnabled,
                  onChanged: (v) {
                    setState(() => _islandEnabled = v);
                    _saveIslandConfig(
                        v ? 'Đã bật Dynamic Island' : 'Đã tắt Dynamic Island');
                  },
                ),
                const SizedBox(height: 8),
                const Text('Màu sắc Dynamic Island',
                    style: TextStyle(fontWeight: FontWeight.w600)),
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
                      _saveIslandConfig(
                          'Đã đổi màu Dynamic Island: ${s.first}');
                    },
                  ),
                ),
                const SizedBox(height: 12),
                const Text('Kích thước viên thuốc',
                    style: TextStyle(fontWeight: FontWeight.w600)),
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
                      _saveIslandConfig(
                          'Đã đổi kích thước Dynamic Island: ${s.first}');
                    },
                  ),
                ),
                const SizedBox(height: 8),
                SwitchListTile(
                  contentPadding: EdgeInsets.zero,
                  title: const Text('Thu nhỏ trình phát',
                      style: TextStyle(fontWeight: FontWeight.w600)),
                  value: _islandMusicEnabled,
                  onChanged: (v) {
                    setState(() => _islandMusicEnabled = v);
                    _saveIslandConfig(v
                        ? 'Đã bật Dynamic Island Music'
                        : 'Đã tắt Dynamic Island Music');
                  },
                ),
                if (wsConnected &&
                    ref.watch(deviceControllerProvider).activeDeviceId != null)
                  LyricsPanel(
                    key: ValueKey(
                        ref.watch(deviceControllerProvider).activeDeviceId),
                    deviceId:
                        ref.watch(deviceControllerProvider).activeDeviceId!,
                  ),
                Row(
                  mainAxisAlignment: MainAxisAlignment.spaceBetween,
                  children: [
                    const Text('Thời gian tự ẩn',
                        style: TextStyle(fontWeight: FontWeight.w600)),
                    Text(
                      '${_islandDurationSec.round()} giây',
                      style: NemoTheme.monoStyle(color: NemoTheme.accentDeep),
                    ),
                  ],
                ),
                Slider(
                  value: _islandDurationSec,
                  min: 3,
                  max: 10,
                  divisions: 7,
                  onChanged: (v) => setState(() => _islandDurationSec = v),
                  onChangeEnd: (_) => _saveIslandConfig(
                      'Đã lưu thời gian hiển thị ${_islandDurationSec.round()}s'),
                ),
                const SizedBox(height: 6),
                SizedBox(
                  width: double.infinity,
                  child: OutlinedButton.icon(
                    onPressed: wsConnected
                        ? () => _send(
                              'island_config',
                              {
                                'action': 'preview',
                                'app': 'messenger',
                                'text':
                                    'Tin nhắn thử nghiệm trên Dynamic Island!',
                              },
                              'Đã gửi xem thử lên Deskbot',
                            )
                        : null,
                    icon: const Icon(CupertinoIcons.sparkles, size: 18),
                    label: const Text('Xem thử trên Deskbot'),
                  ),
                ),
              ],
            ),
          ),
        ),
        const SizedBox(height: 12),
        Card(
          child: Padding(
            padding: const EdgeInsets.all(18),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text('Âm thanh',
                    style: const TextStyle(
                        fontSize: 18,
                        fontWeight: FontWeight.w700,
                        color: NemoTheme.ink)),
                const SizedBox(height: 12),
                DropdownButtonFormField<String>(
                  key: ValueKey((selectedPack, _changingPack)),
                  initialValue: selectedPack,
                  decoration: const InputDecoration(
                    labelText: 'Hiệu ứng âm thanh',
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
                            if (mounted)
                              ScaffoldMessenger.of(context).showSnackBar(SnackBar(
                                  content: Text(
                                      'Đã đổi hiệu ứng âm thanh: ${_soundPacks.firstWhere((p) => p.key == v).value}')));
                          } catch (_) {
                            if (mounted)
                              ScaffoldMessenger.of(context).showSnackBar(
                                  const SnackBar(
                                      content: Text(
                                          'Không xác nhận được thay đổi')));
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
                const SizedBox(height: 14),
                Row(
                  mainAxisAlignment: MainAxisAlignment.spaceBetween,
                  children: [
                    const Text('Âm lượng loa',
                        style: TextStyle(fontWeight: FontWeight.w600)),
                    Text(
                      '${_volumePct.round()}%',
                      style: NemoTheme.monoStyle(color: NemoTheme.accentDeep),
                    ),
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
              ],
            ),
          ),
        ),
        const SizedBox(height: 12),
        Card(
          child: Padding(
            padding: const EdgeInsets.all(18),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text('Nhảy theo nhạc',
                    style: const TextStyle(
                        fontSize: 18,
                        fontWeight: FontWeight.w700,
                        color: NemoTheme.ink)),
                SwitchListTile(
                  contentPadding: EdgeInsets.zero,
                  title: const Text('Tự động nhảy',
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
                DropdownButtonFormField<String>(
                  initialValue: _selectedDance,
                  decoration: const InputDecoration(
                    labelText: 'Điệu nhảy',
                    prefixIcon: Icon(CupertinoIcons.music_note_2, size: 19),
                  ),
                  items: _danceStyles
                      .map((s) =>
                          DropdownMenuItem(value: s.key, child: Text(s.value)))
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
                const SizedBox(height: 10),
                Row(
                  mainAxisAlignment: MainAxisAlignment.spaceBetween,
                  children: [
                    const Text('Độ sôi động',
                        style: TextStyle(fontWeight: FontWeight.w600)),
                    Text(
                      '${_danceIntensity.round()}%',
                      style: NemoTheme.monoStyle(color: NemoTheme.accentDeep),
                    ),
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
            ),
          ),
        ),
        const SizedBox(height: 12),
        Card(
          child: Padding(
            padding: const EdgeInsets.all(18),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text('Phụ đề hội thoại',
                    style: const TextStyle(
                        fontSize: 18,
                        fontWeight: FontWeight.w700,
                        color: NemoTheme.ink)),
                SwitchListTile(
                  contentPadding: EdgeInsets.zero,
                  title: const Text('Hiện phụ đề',
                      style: TextStyle(fontWeight: FontWeight.w600)),
                  value: _subtitlesEnabled,
                  onChanged: (v) {
                    setState(() => _subtitlesEnabled = v);
                    _saveSubtitleConfig(v ? 'Đã bật phụ đề' : 'Đã tắt phụ đề');
                  },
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
                const SizedBox(height: 8),
                const Text('Cỡ chữ phụ đề',
                    style: TextStyle(fontWeight: FontWeight.w600)),
                const SizedBox(height: 8),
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
                const SizedBox(height: 12),
                const Text('Kiểu hiển thị',
                    style: TextStyle(fontWeight: FontWeight.w600)),
                const SizedBox(height: 8),
                Wrap(
                  spacing: 8,
                  runSpacing: 6,
                  children: _subModes.map((m) {
                    final selected = _subDisplayMode == m.key;
                    return ChoiceChip(
                      label: Text(m.value),
                      selected: selected,
                      onSelected: (v) {
                        if (!v) return;
                        setState(() => _subDisplayMode = m.key);
                        _saveSubtitleConfig('Đã đổi kiểu hiển thị phụ đề');
                      },
                    );
                  }).toList(),
                ),
                const SizedBox(height: 12),
                const Text('Màu chữ',
                    style: TextStyle(fontWeight: FontWeight.w600)),
                const SizedBox(height: 8),
                Row(
                  children: _subColors.map((entry) {
                    final selected = _subTextColorHex == entry.key;
                    return Padding(
                      padding: const EdgeInsets.only(right: 10),
                      child: InkWell(
                        borderRadius: BorderRadius.circular(999),
                        onTap: () {
                          setState(() => _subTextColorHex = entry.key);
                          _saveSubtitleConfig('Đã đổi màu chữ phụ đề');
                        },
                        child: Container(
                          width: 32,
                          height: 32,
                          decoration: BoxDecoration(
                            color: entry.value,
                            shape: BoxShape.circle,
                            border: Border.all(
                              color: selected
                                  ? NemoTheme.accent
                                  : const Color(0xFFD4D4D8),
                              width: selected ? 2.6 : 1.2,
                            ),
                            boxShadow: selected
                                ? [
                                    BoxShadow(
                                      color: NemoTheme.accent
                                          .withValues(alpha: 0.3),
                                      blurRadius: 8,
                                    ),
                                  ]
                                : null,
                          ),
                        ),
                      ),
                    );
                  }).toList(),
                ),
                const SizedBox(height: 14),
                Row(
                  mainAxisAlignment: MainAxisAlignment.spaceBetween,
                  children: [
                    const Text('Độ đậm nền',
                        style: TextStyle(fontWeight: FontWeight.w600)),
                    Text(
                      '${((_subBgOpacity / 255) * 100).round()}%',
                      style: NemoTheme.monoStyle(color: NemoTheme.accentDeep),
                    ),
                  ],
                ),
                Slider(
                  value: _subBgOpacity,
                  min: 0,
                  max: 255,
                  divisions: 10,
                  onChanged: (v) => setState(() => _subBgOpacity = v),
                  onChangeEnd: (_) =>
                      _saveSubtitleConfig('Đã lưu độ đậm nền phụ đề'),
                ),
                Row(
                  mainAxisAlignment: MainAxisAlignment.spaceBetween,
                  children: [
                    const Text('Thời gian tự ẩn',
                        style: TextStyle(fontWeight: FontWeight.w600)),
                    Text(
                      '${_subAutoHideSec.round()} giây',
                      style: NemoTheme.monoStyle(color: NemoTheme.accentDeep),
                    ),
                  ],
                ),
                Slider(
                  value: _subAutoHideSec,
                  min: 2,
                  max: 10,
                  divisions: 8,
                  onChanged: (v) => setState(() => _subAutoHideSec = v),
                  onChangeEnd: (_) =>
                      _saveSubtitleConfig('Đã lưu thời gian tự ẩn phụ đề'),
                ),
                const SizedBox(height: 6),
                SizedBox(
                  width: double.infinity,
                  child: OutlinedButton.icon(
                    onPressed: wsConnected
                        ? () => _send(
                              'subtitle_config',
                              {
                                'action': 'preview',
                                'text': _translateToVi
                                    ? 'Xin chào! Mình là Nemo đây'
                                    : 'Hello! I am Deskbot Nemo',
                                'duration_ms': (_subAutoHideSec * 1000).round(),
                              },
                              'Đã gửi xem thử phụ đề lên Deskbot',
                            )
                        : null,
                    icon: const Icon(CupertinoIcons.text_bubble, size: 18),
                    label: const Text('Xem thử phụ đề trên Deskbot'),
                  ),
                ),
              ],
            ),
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
    const double diameter = 224.0;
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
