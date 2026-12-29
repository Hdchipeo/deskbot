import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';
import 'package:go_router/go_router.dart';

import '../../core/media/deskbot_media.dart';
import '../../core/theme/nemo_theme.dart';
import '../scenarios/scenario_catalog.dart';

/// Truthful power summary derived from device telemetry.
/// USB-only / battery-less boards reporting `0` are never surfaced as alarming `0%`.
class NemoPowerStatus {
  const NemoPowerStatus({
    required this.label,
    required this.icon,
    required this.semanticsLabel,
  });

  final String label;
  final IconData icon;
  final String semanticsLabel;

  static NemoPowerStatus? fromTelemetry(
    Map<String, dynamic> t, {
    required bool online,
  }) {
    if (!online) return null;
    final raw = t['batt'] ?? t['battery_pct'];
    final charging = t['chg'] == true || t['charging'] == true;
    final discharging = t['discharging'] == true;
    final usbGood = t['ext_pwr'] == true || t['external_power_good'] == true;

    if (raw is num && raw > 0 && raw <= 100) {
      final pct = raw.toInt();
      return NemoPowerStatus(
        label: '$pct%',
        icon: charging
            ? Icons.battery_charging_full_rounded
            : pct <= 20
                ? Icons.battery_2_bar_rounded
                : Icons.battery_std_rounded,
        semanticsLabel: charging ? 'Đang sạc $pct%' : 'Pin $pct%',
      );
    }
    if (raw is num && raw == 0) {
      if (charging) {
        return const NemoPowerStatus(
          label: 'Đang sạc',
          icon: Icons.battery_charging_full_rounded,
          semanticsLabel: 'Đang sạc pin',
        );
      }
      if (discharging) {
        return const NemoPowerStatus(
          label: 'Pin yếu',
          icon: Icons.battery_alert_rounded,
          semanticsLabel: 'Pin yếu',
        );
      }
    }
    if (usbGood) {
      return const NemoPowerStatus(
        label: 'Nguồn USB',
        icon: Icons.power_rounded,
        semanticsLabel: 'Đang dùng nguồn USB',
      );
    }
    return null;
  }
}

/// Product-first hero card for Nemo Home (`NEMO_UI_UX_STANDARD.md` v1.0 §3.1).
class NemoHomeHeroCard extends StatelessWidget {
  const NemoHomeHeroCard({
    super.key,
    required this.name,
    required this.statusLabel,
    required this.online,
    required this.connecting,
    required this.activityLabel,
    required this.power,
    required this.runningScenario,
    required this.telemetry,
    required this.busy,
    required this.hasDevice,
    required this.imageHeight,
    required this.onPlay,
    required this.onStop,
  });

  final String name;
  final String statusLabel;
  final bool online;
  final bool connecting;
  final String activityLabel;
  final NemoPowerStatus? power;
  final String? runningScenario;
  final Map<String, dynamic> telemetry;
  final bool busy;
  final bool hasDevice;
  final double imageHeight;
  final VoidCallback onPlay;
  final VoidCallback onStop;

  void _openDetails(BuildContext context) {
    final c = context.nemoColors;
    final themeKey = telemetry['theme'] ?? telemetry['eye_theme'];
    final eyeLabel =
        themeKey is String ? NemoTheme.eyeThemeLabels[themeKey] : null;
    final sdMounted = telemetry['sd_mounted'];
    final bleConnected = telemetry['ble_ios_connected'] == true;
    final powerLabel = power?.label;

    final content = SafeArea(
      top: false,
      child: SingleChildScrollView(
        padding: const EdgeInsets.fromLTRB(20, 4, 20, 20),
        child: Column(
          mainAxisSize: MainAxisSize.min,
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: [
            Row(
              children: [
                Expanded(
                  child: Text(
                    'Chi tiết $name',
                    style: Theme.of(context).textTheme.titleMedium,
                  ),
                ),
                IconButton(
                  tooltip: 'Đóng',
                  constraints:
                      const BoxConstraints(minWidth: 48, minHeight: 48),
                  onPressed: () => Navigator.of(context).pop(),
                  icon: const Icon(Icons.close_rounded),
                ),
              ],
            ),
            const SizedBox(height: 8),
            _DetailRow(
              icon: Icons.circle,
              iconColor: online ? c.success : c.textMuted,
              iconSize: 10,
              label: 'Trạng thái',
              value: statusLabel,
            ),
            Divider(height: 1, color: c.border),
            if (powerLabel != null) ...[
              _DetailRow(
                icon: power!.icon,
                iconColor: c.textSecondary,
                label: 'Nguồn điện',
                value: powerLabel,
              ),
              Divider(height: 1, color: c.border),
            ],
            if (online && sdMounted is bool) ...[
              _DetailRow(
                icon: Icons.sd_card_outlined,
                iconColor: c.textSecondary,
                label: 'Thẻ nhớ SD',
                value: sdMounted ? 'SD sẵn sàng' : 'Chưa có SD',
              ),
              Divider(height: 1, color: c.border),
            ],
            if (online && eyeLabel != null) ...[
              _DetailRow(
                icon: Icons.visibility_outlined,
                iconColor: c.textSecondary,
                label: 'Chủ đề mắt',
                value: eyeLabel,
              ),
              Divider(height: 1, color: c.border),
            ],
            if (online && bleConnected) ...[
              _DetailRow(
                icon: CupertinoIcons.bluetooth,
                iconColor: c.textSecondary,
                label: 'Bluetooth',
                value: 'Đã kết nối iPhone',
              ),
              Divider(height: 1, color: c.border),
            ],
            if (!online)
              Padding(
                padding: const EdgeInsets.symmetric(vertical: 12),
                child: Text(
                  'Thông tin thẻ nhớ, chủ đề mắt và Bluetooth sẽ cập nhật khi Nemo trực tuyến.',
                  style: Theme.of(context).textTheme.bodySmall,
                ),
              ),
            const SizedBox(height: 12),
            OutlinedButton.icon(
              onPressed: () {
                Navigator.of(context).pop();
                context.push('/devices');
              },
              icon: const Icon(CupertinoIcons.device_phone_portrait, size: 18),
              label: const Text('Quản lý thiết bị'),
            ),
          ],
        ),
      ),
    );

    if (MediaQuery.sizeOf(context).width < 600) {
      showModalBottomSheet<void>(
        context: context,
        isScrollControlled: true,
        showDragHandle: true,
        builder: (_) => content,
      );
    } else {
      showDialog<void>(
        context: context,
        builder: (_) => Dialog(
          child: ConstrainedBox(
            constraints: const BoxConstraints(maxWidth: 420),
            child: Padding(
              padding: const EdgeInsets.only(top: 12),
              child: content,
            ),
          ),
        ),
      );
    }
  }

  @override
  Widget build(BuildContext context) {
    final c = context.nemoColors;
    final textTheme = Theme.of(context).textTheme;
    final scenarioTitle = runningScenario != null
        ? ScenarioCatalog.displayTitle(runningScenario!)
        : null;

    return Card(
      clipBehavior: Clip.antiAlias,
      shape: RoundedRectangleBorder(
        borderRadius: BorderRadius.circular(NemoTheme.radiusLarge),
        side: BorderSide(color: c.border),
      ),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: [
          // Product-first Nemo visual stage: genuine muted-loop clip with poster & reduced-motion fallback.
          Semantics(
            image: true,
            label: 'Ảnh sản phẩm robot $name',
            child: Container(
              height: imageHeight,
              color: c.subtleSurface,
              child: Builder(
                builder: (context) {
                  final reduceMotion = MediaQuery.disableAnimationsOf(context);
                  final posterPath = DeskbotMedia.heroFor(
                    width: MediaQuery.sizeOf(context).width,
                    dark: Theme.of(context).brightness == Brightness.dark,
                  );
                  final poster = Image.asset(
                    posterPath,
                    fit: BoxFit.cover,
                    alignment: const Alignment(0.0, -0.05),
                    excludeFromSemantics: true,
                    errorBuilder: (_, __, ___) => Image.asset(
                      DeskbotMedia.frontPhoto,
                      fit: BoxFit.cover,
                      excludeFromSemantics: true,
                    ),
                  );
                  return Stack(
                    fit: StackFit.expand,
                    children: [
                      if (reduceMotion)
                        poster
                      else
                        Image.asset(
                          DeskbotMedia.heroLoop,
                          fit: BoxFit.cover,
                          alignment: const Alignment(0.0, -0.05),
                          gaplessPlayback: true,
                          excludeFromSemantics: true,
                          frameBuilder: (_, child, frame, __) =>
                              frame == null ? poster : child,
                          errorBuilder: (_, __, ___) => poster,
                        ),
                      Positioned(
                        left: 0,
                        right: 0,
                        bottom: 0,
                        height: 36,
                        child: DecoratedBox(
                          decoration: BoxDecoration(
                            gradient: LinearGradient(
                              begin: Alignment.topCenter,
                              end: Alignment.bottomCenter,
                              colors: [
                                Colors.transparent,
                                c.surface.withValues(alpha: 0.22),
                              ],
                            ),
                          ),
                        ),
                      ),
                    ],
                  );
                },
              ),
            ),
          ),
          Padding(
            padding: const EdgeInsets.all(16),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.stretch,
              children: [
                // Name + single truthful online/offline badge
                Wrap(
                  spacing: 8,
                  runSpacing: 6,
                  alignment: WrapAlignment.spaceBetween,
                  crossAxisAlignment: WrapCrossAlignment.center,
                  children: [
                    Semantics(
                      header: true,
                      child: Text(
                        name,
                        maxLines: 1,
                        overflow: TextOverflow.ellipsis,
                        style: textTheme.headlineSmall,
                      ),
                    ),
                    _HeroStatusPill(
                      label: statusLabel,
                      online: online,
                      connecting: connecting,
                    ),
                  ],
                ),
                const SizedBox(height: 8),
                // Actual activity + optional valid power + collapsed details trigger
                Row(
                  crossAxisAlignment: CrossAxisAlignment.center,
                  children: [
                    Expanded(
                      child: Wrap(
                        spacing: 12,
                        runSpacing: 6,
                        crossAxisAlignment: WrapCrossAlignment.center,
                        children: [
                          Row(
                            mainAxisSize: MainAxisSize.min,
                            children: [
                              Icon(
                                online
                                    ? CupertinoIcons.waveform_path
                                    : CupertinoIcons.wifi_slash,
                                size: 16,
                                color: online ? c.accentText : c.textSecondary,
                              ),
                              const SizedBox(width: 6),
                              Flexible(
                                child: Text(
                                  activityLabel,
                                  style: textTheme.bodyMedium?.copyWith(
                                    color: c.textSecondary,
                                    fontWeight: FontWeight.w500,
                                  ),
                                ),
                              ),
                            ],
                          ),
                          if (power != null)
                            Semantics(
                              label: power!.semanticsLabel,
                              excludeSemantics: true,
                                child: Row(
                                  mainAxisSize: MainAxisSize.min,
                                  children: [
                                    Icon(power!.icon,
                                        size: 16, color: c.textSecondary),
                                    const SizedBox(width: 4),
                                    Flexible(
                                      child: Text(
                                        power!.label,
                                        overflow: TextOverflow.ellipsis,
                                        style: textTheme.bodySmall?.copyWith(
                                          color: c.textSecondary,
                                          fontWeight: FontWeight.w500,
                                        ),
                                      ),
                                    ),
                                  ],
                                ),
                            ),
                        ],
                      ),
                    ),
                    if (hasDevice)
                      IconButton(
                        tooltip: 'Chi tiết thiết bị',
                        constraints:
                            const BoxConstraints(minWidth: 48, minHeight: 48),
                        onPressed: () => _openDetails(context),
                        icon: Icon(Icons.info_outline_rounded,
                            size: 21, color: c.textSecondary),
                      ),
                  ],
                ),
                const SizedBox(height: 12),
                Divider(height: 1, color: c.border),
                const SizedBox(height: 12),
                // Scenario controls (truthful title only when actually running)
                Row(
                  crossAxisAlignment: CrossAxisAlignment.center,
                  children: [
                    if (scenarioTitle != null) ...[
                      Expanded(
                        child: Column(
                          crossAxisAlignment: CrossAxisAlignment.start,
                          mainAxisSize: MainAxisSize.min,
                          children: [
                            Text(
                              'Kịch bản đang chạy',
                              style: textTheme.bodySmall,
                            ),
                            Text(
                              scenarioTitle,
                              style: textTheme.titleSmall,
                            ),
                          ],
                        ),
                      ),
                      const SizedBox(width: 8),
                      IconButton.outlined(
                        tooltip: 'Dừng kịch bản',
                        constraints:
                            const BoxConstraints(minWidth: 48, minHeight: 48),
                        onPressed: online && !busy ? onStop : null,
                        icon: const Icon(CupertinoIcons.stop_fill, size: 18),
                      ),
                    ] else ...[
                      Expanded(
                        child: FilledButton.icon(
                          onPressed: online && !busy ? onPlay : null,
                          icon: busy
                              ? SizedBox(
                                  width: 16,
                                  height: 16,
                                  child: CircularProgressIndicator(
                                    strokeWidth: 2,
                                    color: c.onAccent,
                                  ),
                                )
                              : const Icon(CupertinoIcons.play_fill, size: 16),
                          label: Text(
                            busy ? 'Đang gửi…' : 'Chạy kịch bản',
                          ),
                        ),
                      ),
                      const SizedBox(width: 8),
                      IconButton.outlined(
                        tooltip: 'Dừng kịch bản',
                        constraints:
                            const BoxConstraints(minWidth: 48, minHeight: 48),
                        onPressed: online && !busy ? onStop : null,
                        icon: const Icon(CupertinoIcons.stop_fill, size: 18),
                      ),
                    ],
                  ],
                ),
              ],
            ),
          ),
        ],
      ),
    );
  }
}

class _HeroStatusPill extends StatelessWidget {
  const _HeroStatusPill({
    required this.label,
    required this.online,
    required this.connecting,
  });

  final String label;
  final bool online;
  final bool connecting;

  @override
  Widget build(BuildContext context) {
    final c = context.nemoColors;
    final bg = online
        ? c.successWash
        : connecting
            ? c.accentWash
            : c.subtleSurface;
    final dotColor = online
        ? c.success
        : connecting
            ? c.accent
            : c.textMuted;
    final fg = online
        ? c.successInk
        : connecting
            ? c.accentText
            : c.textSecondary;

    return DecoratedBox(
      decoration: BoxDecoration(
        color: bg,
        borderRadius: BorderRadius.circular(999),
        border: Border.all(
          color: online ? c.success.withValues(alpha: 0.25) : c.border,
        ),
      ),
      child: Padding(
        padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 5),
        child: Row(
          mainAxisSize: MainAxisSize.min,
          children: [
            Icon(Icons.circle, size: 8, color: dotColor),
            const SizedBox(width: 6),
            Flexible(
              child: Text(
                label,
                maxLines: 1,
                overflow: TextOverflow.ellipsis,
                style: Theme.of(context).textTheme.labelMedium?.copyWith(
                      color: fg,
                      fontWeight: FontWeight.w600,
                    ),
              ),
            ),
          ],
        ),
      ),
    );
  }
}

class _DetailRow extends StatelessWidget {
  const _DetailRow({
    required this.icon,
    required this.iconColor,
    required this.label,
    required this.value,
    this.iconSize = 18,
  });

  final IconData icon;
  final Color iconColor;
  final double iconSize;
  final String label;
  final String value;

  @override
  Widget build(BuildContext context) {
    final textTheme = Theme.of(context).textTheme;
    return ConstrainedBox(
      constraints: const BoxConstraints(minHeight: 56),
      child: Row(
        children: [
          SizedBox(
            width: 28,
            child: Center(
              child: Icon(icon, size: iconSize, color: iconColor),
            ),
          ),
          const SizedBox(width: 8),
          Expanded(
            child: Text(label, style: textTheme.bodyMedium),
          ),
          Flexible(
            child: Text(
              value,
              style: textTheme.bodyMedium?.copyWith(
                fontWeight: FontWeight.w600,
              ),
            ),
          ),
        ],
      ),
    );
  }
}

enum DiscoveryArtKind { conversation, interaction, voice }

/// Original Nemo discovery card artwork using verified Deskbot-2 anatomy:
/// round white shell, dark AMOLED face, cyan eyes, red collar base, zero buttons.
class NemoDiscoveryArtwork extends StatelessWidget {
  const NemoDiscoveryArtwork({super.key, required this.kind});

  final DiscoveryArtKind kind;

  @override
  Widget build(BuildContext context) {
    final c = context.nemoColors;
    final (assetPath, studioBg) = switch (kind) {
      DiscoveryArtKind.conversation => (
          DeskbotMedia.cardWakeRender,
          const Color(0xFFDCDCDE),
        ),
      DiscoveryArtKind.interaction => (
          DeskbotMedia.cardTouchRender,
          const Color(0xFFDCDCDE),
        ),
      DiscoveryArtKind.voice => (
          DeskbotMedia.cardRestRender,
          const Color(0xFFC2C4C6),
        ),
    };
    return DecoratedBox(
      decoration: BoxDecoration(color: studioBg),
      child: Image.asset(
        assetPath,
        fit: BoxFit.contain,
        alignment: Alignment.center,
        excludeFromSemantics: true,
        errorBuilder: (_, __, ___) => CustomPaint(
          painter: _DiscoveryArtPainter(
            kind: kind,
            accent: c.accent,
            stage: c.subtleSurface,
            border: c.border,
          ),
        ),
      ),
    );
  }
}

class _DiscoveryArtPainter extends CustomPainter {
  const _DiscoveryArtPainter({
    required this.kind,
    required this.accent,
    required this.stage,
    required this.border,
  });

  final DiscoveryArtKind kind;
  final Color accent;
  final Color stage;
  final Color border;

  static const _eyeCyan = Color(0xFF35DCFF);
  static const _baseRed = Color(0xFFAC3D35);
  static const _shellWhite = Color(0xFFFFFCF5);
  static const _shellOutline = Color(0xFFCCC7C1);

  Paint _fill(Color color) => Paint()..color = color;
  Paint _stroke(Color color, double width) => Paint()
    ..color = color
    ..style = PaintingStyle.stroke
    ..strokeWidth = width
    ..strokeCap = StrokeCap.round
    ..strokeJoin = StrokeJoin.round;

  @override
  void paint(Canvas canvas, Size size) {
    canvas.drawRect(Offset.zero & size, _fill(stage));
    final cx = size.width * 0.5;
    final cy = size.height * (kind == DiscoveryArtKind.interaction ? 0.60 : 0.54);
    final r = (size.height * (kind == DiscoveryArtKind.interaction ? 0.27 : 0.31))
        .clamp(22.0, 38.0);

    // Subtle desk shadow + red collar base + neck
    canvas.drawOval(
      Rect.fromCenter(
        center: Offset(cx, cy + r * 1.15),
        width: r * 1.75,
        height: r * 0.24,
      ),
      _fill(const Color(0x160B0B0E)),
    );
    canvas.drawRRect(
      RRect.fromRectAndRadius(
        Rect.fromCenter(
          center: Offset(cx, cy + r * 1.02),
          width: r * 1.38,
          height: r * 0.28,
        ),
        Radius.circular(r * 0.14),
      ),
      _fill(_baseRed),
    );
    canvas.drawRRect(
      RRect.fromRectAndRadius(
        Rect.fromCenter(
          center: Offset(cx, cy + r * 0.80),
          width: r * 0.34,
          height: r * 0.30,
        ),
        Radius.circular(r * 0.08),
      ),
      _fill(const Color(0xFF373737)),
    );

    // Side red ear accents (matching real Nemo shell)
    for (final side in const [-1.0, 1.0]) {
      canvas.drawRRect(
        RRect.fromRectAndRadius(
          Rect.fromCenter(
            center: Offset(cx + side * (r * 0.99), cy - r * 0.02),
            width: r * 0.16,
            height: r * 0.44,
          ),
          Radius.circular(r * 0.08),
        ),
        _fill(_baseRed),
      );
    }

    // Round white shell + dark AMOLED face
    final faceCenter = Offset(cx, cy - r * 0.02);
    canvas.drawCircle(faceCenter, r, _fill(_shellWhite));
    canvas.drawCircle(faceCenter, r, _stroke(_shellOutline, 1.2));
    canvas.drawCircle(faceCenter, r * 0.82, _fill(NemoTheme.obsidian));

    // Recognizable cyan eyes
    final eyeH = kind == DiscoveryArtKind.interaction ? r * 0.34 : r * 0.40;
    final eyeW = r * 0.27;
    for (final side in const [-1.0, 1.0]) {
      canvas.drawRRect(
        RRect.fromRectAndRadius(
          Rect.fromCenter(
            center: Offset(cx + side * r * 0.30, cy - r * 0.03),
            width: eyeW,
            height: eyeH,
          ),
          Radius.circular(eyeW * 0.42),
        ),
        _fill(_eyeCyan),
      );
    }

    switch (kind) {
      case DiscoveryArtKind.conversation:
        final bubble = Rect.fromCenter(
          center: Offset(cx + r * 1.16, cy - r * 0.72),
          width: r * 0.92,
          height: r * 0.58,
        );
        canvas.drawRRect(
          RRect.fromRectAndRadius(bubble, Radius.circular(r * 0.22)),
          _fill(accent),
        );
        // Tiny speech tail
        final tail = Path()
          ..moveTo(bubble.left + r * 0.16, bubble.bottom - 1)
          ..lineTo(bubble.left + r * 0.06, bubble.bottom + r * 0.18)
          ..lineTo(bubble.left + r * 0.34, bubble.bottom - 1)
          ..close();
        canvas.drawPath(tail, _fill(accent));
        for (final dx in const [-0.18, 0.0, 0.18]) {
          canvas.drawCircle(
            Offset(bubble.center.dx + dx * r, bubble.center.dy),
            r * 0.055,
            _fill(Colors.white),
          );
        }
      case DiscoveryArtKind.interaction:
        // Forehead swipe cue hovering cleanly above Nemo's round shell.
        final start = Offset(cx - r * 0.52, cy - r * 1.12);
        final end = Offset(cx + r * 0.52, cy - r * 1.12);
        canvas.drawCircle(start, r * 0.14, _fill(accent));
        final swipePath = Path()
          ..moveTo(start.dx, start.dy)
          ..quadraticBezierTo(cx, cy - r * 1.48, end.dx, end.dy);
        canvas.drawPath(swipePath, _stroke(accent, 2.4));
        canvas.save();
        canvas.translate(end.dx, end.dy);
        canvas.rotate(0.55);
        canvas.drawPath(
          Path()
            ..moveTo(-5, -4)
            ..lineTo(1, 0)
            ..lineTo(-5, 4),
          _stroke(accent, 2.4),
        );
        canvas.restore();
      case DiscoveryArtKind.voice:
        // Clean balanced soundwave bars beside Nemo
        const bars = [0.30, 0.56, 0.40, 0.68, 0.32];
        final startX = cx + r * 1.18;
        for (var i = 0; i < bars.length; i++) {
          final x = startX + i * (r * 0.17);
          final halfH = r * bars[i] * 0.55;
          canvas.drawLine(
            Offset(x, cy - r * 0.05 - halfH),
            Offset(x, cy - r * 0.05 + halfH),
            _stroke(accent.withValues(alpha: 0.62 + (i % 2) * 0.34), 2.8),
          );
        }
    }
  }

  @override
  bool shouldRepaint(covariant _DiscoveryArtPainter oldDelegate) =>
      kind != oldDelegate.kind ||
      accent != oldDelegate.accent ||
      stage != oldDelegate.stage ||
      border != oldDelegate.border;
}

/// Discovery card used in "Khám phá Nemo" grid (`NEMO_UI_UX_STANDARD.md` v1.0 §3.1).
class NemoDiscoveryCard extends StatelessWidget {
  const NemoDiscoveryCard({
    super.key,
    required this.title,
    required this.actionLabel,
    required this.visual,
    required this.onTap,
    this.completed = false,
  });

  final String title;
  final String actionLabel;
  final Widget visual;
  final VoidCallback onTap;
  final bool completed;

  @override
  Widget build(BuildContext context) {
    final c = context.nemoColors;
    final textTheme = Theme.of(context).textTheme;
    return Semantics(
      button: true,
      label: completed ? '$title. Đã hoàn thành. $actionLabel' : '$title. $actionLabel',
      excludeSemantics: true,
      child: Card(
        clipBehavior: Clip.antiAlias,
        shape: RoundedRectangleBorder(
          borderRadius: BorderRadius.circular(NemoTheme.radiusCard),
          side: BorderSide(color: c.border),
        ),
        child: InkWell(
          onTap: onTap,
          child: Builder(
            builder: (context) {
              final screenWidth = MediaQuery.sizeOf(context).width;
              final imgHeight = screenWidth >= 1024
                  ? 164.0
                  : screenWidth >= 840
                      ? 136.0
                      : 108.0;
              return Column(
                crossAxisAlignment: CrossAxisAlignment.stretch,
                children: [
                  SizedBox(
                    height: imgHeight,
                    child: Stack(
                      fit: StackFit.expand,
                      children: [
                        visual,
                        if (completed)
                          Positioned(
                            top: 8,
                            right: 8,
                            child: Container(
                              padding: const EdgeInsets.all(4),
                              decoration: BoxDecoration(
                                color: c.surface,
                                shape: BoxShape.circle,
                                border: Border.all(
                                  color: c.success.withValues(alpha: 0.4),
                                ),
                              ),
                              child: Icon(
                                Icons.check_rounded,
                                size: 14,
                                color: c.successInk,
                              ),
                            ),
                          ),
                      ],
                    ),
                  ),
                  Padding(
                    padding: const EdgeInsets.fromLTRB(12, 10, 12, 12),
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.start,
                      mainAxisSize: MainAxisSize.min,
                      children: [
                        Text(
                          title,
                          maxLines: 2,
                          overflow: TextOverflow.ellipsis,
                          style: textTheme.titleSmall,
                        ),
                        const SizedBox(height: 4),
                        Row(
                          children: [
                            Expanded(
                              child: Text(
                                actionLabel,
                                maxLines: 2,
                                overflow: TextOverflow.ellipsis,
                                style: textTheme.bodySmall?.copyWith(
                                  color: c.accentText,
                                  fontWeight: FontWeight.w500,
                                ),
                              ),
                            ),
                            const SizedBox(width: 4),
                            Icon(
                              CupertinoIcons.chevron_right,
                              size: 14,
                              color: c.accentText,
                            ),
                          ],
                        ),
                      ],
                    ),
                  ),
                ],
              );
            },
          ),
        ),
      ),
    );
  }
}
