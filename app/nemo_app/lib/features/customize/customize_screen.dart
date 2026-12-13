import 'dart:async';

import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/network/ws_client.dart';
import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';

class CustomizeScreen extends ConsumerStatefulWidget {
  const CustomizeScreen({super.key});

  @override
  ConsumerState<CustomizeScreen> createState() => _CustomizeScreenState();
}

class _CustomizeScreenState extends ConsumerState<CustomizeScreen> {
  static const List<String> _soundPacks = [
    'deskbot_core',
    'r2d2_droid',
    'cute_chime',
    'retro_8bit',
  ];

  static const List<String> _danceStyles = [
    'auto',
    'lofi_sway',
    'pop_bounce',
    'party_figure8',
    'funk_double_tap',
    'acoustic_drift',
    'waltz_glide',
    'swing_sway',
  ];

  String _selectedEye = 'emo_classic';
  String _selectedPack = _soundPacks.first;
  String _selectedDance = _danceStyles.first;
  double _volumePct = 75;
  double _danceIntensity = 80;
  bool _danceEnabled = true;
  bool _subtitlesEnabled = true;
  bool _translateToVi = true;
  int _tzOffsetMin = 420;

  Future<void> _send(String cmd, Map<String, dynamic> params, String okLabel) async {
    try {
      await ref.read(deviceControllerProvider.notifier).sendRpc(cmd, params: params);
      if (mounted) {
        ScaffoldMessenger.of(context).showSnackBar(SnackBar(content: Text(okLabel)));
      }
    } catch (_) {
      if (mounted) {
        ScaffoldMessenger.of(context).showSnackBar(
          SnackBar(content: Text('Không gửi được lệnh ($cmd): thiết bị ngoại tuyến')),
        );
      }
    }
  }

  @override
  Widget build(BuildContext context) {
    final wsConnected = ref.watch(deviceControllerProvider).wsState == WsConnectionState.connected;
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
                Row(
                  children: [
                    Text('01 / MÀN HÌNH AMOLED 466×466', style: NemoTheme.eyebrowStyle()),
                    const Spacer(),
                    Text(
                      activeTheme.key,
                      style: NemoTheme.monoStyle(size: 11, color: NemoTheme.inkMuted),
                    ),
                  ],
                ),
                const SizedBox(height: 16),
                Center(
                  child: DeskbotAmoledPreview(
                    theme: activeTheme,
                    showSubtitle: _subtitlesEnabled,
                    subtitleText: _translateToVi ? 'Xin chào! Mình là Nemo' : 'Hello! I am Nemo',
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
                      onTap: () {
                        setState(() => _selectedEye = spec.key);
                        if (wsConnected) {
                          _send('set_eye_theme', {'theme': spec.key}, 'Đã áp dụng mắt: ${spec.label}');
                        }
                      },
                      child: Container(
                        padding: const EdgeInsets.all(6),
                        decoration: BoxDecoration(
                          color: selected ? NemoTheme.accentSoft : NemoTheme.canvas,
                          borderRadius: BorderRadius.circular(14),
                          border: Border.all(
                            color: selected ? const Color(0xFFB43A00) : NemoTheme.border,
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
                                fontWeight: selected ? FontWeight.w700 : FontWeight.w600,
                                color: selected ? NemoTheme.accentDeep : NemoTheme.ink,
                              ),
                            ),
                          ],
                        ),
                      ),
                    );
                  },
                ),
                const SizedBox(height: 14),
                SizedBox(
                  width: double.infinity,
                  child: FilledButton.icon(
                    onPressed: wsConnected
                        ? () => _send(
                              'set_eye_theme',
                              {'theme': _selectedEye},
                              'Đã lưu Theme Mắt vào NVS',
                            )
                        : null,
                    icon: const Icon(CupertinoIcons.checkmark_alt_circle, size: 18),
                    label: const Text('Áp dụng & Lưu NVS'),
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
                Text('02 / ÂM THANH & LOA', style: NemoTheme.eyebrowStyle()),
                const SizedBox(height: 12),
                DropdownButtonFormField<String>(
                  initialValue: _selectedPack,
                  decoration: const InputDecoration(
                    labelText: 'Gói hiệu ứng âm thanh',
                    prefixIcon: Icon(CupertinoIcons.speaker_2, size: 19),
                  ),
                  items: _soundPacks.map((p) => DropdownMenuItem(value: p, child: Text(p))).toList(),
                  onChanged: (v) {
                    if (v == null) return;
                    setState(() => _selectedPack = v);
                    _send('set_sound_pack', {'pack': v}, 'Đã chọn gói âm thanh: $v');
                  },
                ),
                const SizedBox(height: 14),
                Row(
                  mainAxisAlignment: MainAxisAlignment.spaceBetween,
                  children: [
                    const Text('Âm lượng loa', style: TextStyle(fontWeight: FontWeight.w600)),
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
                Text('03 / CHUYỂN ĐỘNG & NHẢY THEO NHẠC', style: NemoTheme.eyebrowStyle()),
                SwitchListTile(
                  contentPadding: EdgeInsets.zero,
                  title: const Text('Nhảy theo nhạc (Dance Engine)', style: TextStyle(fontWeight: FontWeight.w600)),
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
                    labelText: 'Phong cách nhảy',
                    prefixIcon: Icon(CupertinoIcons.music_note_2, size: 19),
                  ),
                  items: _danceStyles.map((s) => DropdownMenuItem(value: s, child: Text(s))).toList(),
                  onChanged: (v) {
                    if (v == null) return;
                    setState(() => _selectedDance = v);
                    _send(
                      'set_dance_mode',
                      {
                        'enabled': _danceEnabled,
                        'style': v,
                        'dance_intensity_pct': _danceIntensity.round(),
                      },
                      'Đã đổi phong cách nhảy: $v',
                    );
                  },
                ),
                const SizedBox(height: 10),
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
                    'Đã lưu cường độ nhảy ${v.round()}%',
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
                Text('04 / PHỤ ĐỀ & MÚI GIỜ RTC', style: NemoTheme.eyebrowStyle()),
                SwitchListTile(
                  contentPadding: EdgeInsets.zero,
                  title: const Text('Hiển thị phụ đề hội thoại'),
                  value: _subtitlesEnabled,
                  onChanged: (v) {
                    setState(() => _subtitlesEnabled = v);
                    _send(
                      'subtitle_config',
                      {'action': 'set', 'enabled': v, 'translate_to_vi': _translateToVi},
                      'Đã cập nhật phụ đề',
                    );
                  },
                ),
                SwitchListTile(
                  contentPadding: EdgeInsets.zero,
                  title: const Text('Dịch phụ đề sang Tiếng Việt'),
                  value: _translateToVi,
                  onChanged: (v) {
                    setState(() => _translateToVi = v);
                    _send(
                      'subtitle_config',
                      {'action': 'set', 'enabled': _subtitlesEnabled, 'translate_to_vi': v},
                      'Đã cập nhật chế độ dịch',
                    );
                  },
                ),
                const SizedBox(height: 8),
                DropdownButtonFormField<int>(
                  initialValue: _tzOffsetMin,
                  decoration: const InputDecoration(
                    labelText: 'Múi giờ Deskbot',
                    prefixIcon: Icon(CupertinoIcons.globe, size: 19),
                  ),
                  items: const [
                    DropdownMenuItem(value: 420, child: Text('UTC+7 (Việt Nam)')),
                    DropdownMenuItem(value: 480, child: Text('UTC+8 (Singapore / China)')),
                    DropdownMenuItem(value: 540, child: Text('UTC+9 (Japan / Korea)')),
                    DropdownMenuItem(value: 0, child: Text('UTC+0')),
                  ],
                  onChanged: (v) {
                    if (v == null) return;
                    setState(() => _tzOffsetMin = v);
                    _send(
                      'set_timezone',
                      {
                        'tz_offset_min': v,
                        'epoch_utc': DateTime.now().millisecondsSinceEpoch ~/ 1000,
                      },
                      'Đã đồng bộ múi giờ & đồng hồ RTC',
                    );
                  },
                ),
              ],
            ),
          ),
        ),
      ],
    );
  }
}

/// True-to-hardware 466x466 round AMOLED preview matching `deskbot_eyes.cpp` proportions:
/// eyeWidth=86/466, eyeHeight=122/466, eyeSpacing=78/466, cornerRadius=(38/466)*cornerScale.
class DeskbotAmoledPreview extends StatefulWidget {
  const DeskbotAmoledPreview({
    super.key,
    required this.theme,
    required this.showSubtitle,
    required this.subtitleText,
  });

  final EyeThemeSpec theme;
  final bool showSubtitle;
  final String subtitleText;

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
                bottom: diameter * (26 / 466),
                child: ConstrainedBox(
                  constraints: BoxConstraints(maxWidth: diameter * (286 / 466)),
                  child: Container(
                    padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 4.5),
                    decoration: BoxDecoration(
                      color: const Color(0xAA16181F),
                      borderRadius: BorderRadius.circular(12),
                      border: Border.all(color: const Color(0x28FFFFFF)),
                    ),
                    child: Text(
                      widget.subtitleText,
                      maxLines: 1,
                      overflow: TextOverflow.ellipsis,
                      textAlign: TextAlign.center,
                      style: const TextStyle(
                        color: Colors.white,
                        fontSize: 10,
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
      ..maskFilter = MaskFilter.blur(BlurStyle.normal, isThumbnail ? 4.0 : 12.0);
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
        canvas.drawLine(Offset(cx - spacing - w * 0.5, y), Offset(cx - spacing + w * 0.5, y), scanPaint);
        canvas.drawLine(Offset(cx + spacing - w * 0.5, y), Offset(cx + spacing + w * 0.5, y), scanPaint);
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
