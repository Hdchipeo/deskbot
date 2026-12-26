import 'dart:math' as math;

import 'package:flutter/material.dart';

import '../../core/theme/nemo_theme.dart';

/// Outlined Studio-styled button for Google OAuth Sign-In / Sign-Up.
class GoogleAuthButton extends StatelessWidget {
  const GoogleAuthButton({
    super.key,
    required this.label,
    required this.onPressed,
    this.busy = false,
  });

  final String label;
  final VoidCallback? onPressed;
  final bool busy;

  @override
  Widget build(BuildContext context) {
    return SizedBox(
      height: 46,
      child: OutlinedButton(
        onPressed: busy ? null : onPressed,
        style: OutlinedButton.styleFrom(
          backgroundColor: Colors.white,
          foregroundColor: NemoTheme.ink,
          side: const BorderSide(color: NemoTheme.border, width: 1.2),
          shape: RoundedRectangleBorder(
            borderRadius: BorderRadius.circular(14),
          ),
          textStyle: const TextStyle(
            fontSize: 14,
            fontWeight: FontWeight.w600,
          ),
        ),
        child: Row(
          mainAxisAlignment: MainAxisAlignment.center,
          children: [
            const CustomPaint(
              size: Size(18, 18),
              painter: _GoogleLogoPainter(),
            ),
            const SizedBox(width: 10),
            Flexible(
              child: Text(
                label,
                maxLines: 1,
                overflow: TextOverflow.ellipsis,
              ),
            ),
          ],
        ),
      ),
    );
  }
}

class _GoogleLogoPainter extends CustomPainter {
  const _GoogleLogoPainter();

  @override
  void paint(Canvas canvas, Size size) {
    final center = Offset(size.width / 2, size.height / 2);
    final strokeWidth = size.width * 0.21;
    final radius = (size.width - strokeWidth) / 2;
    final rect = Rect.fromCircle(center: center, radius: radius);

    Paint arcPaint(Color color) => Paint()
      ..color = color
      ..style = PaintingStyle.stroke
      ..strokeWidth = strokeWidth
      ..strokeCap = StrokeCap.butt;

    // Red top-left arc
    canvas.drawArc(
      rect,
      _deg(-140),
      _deg(95),
      false,
      arcPaint(const Color(0xFFEA4335)),
    );
    // Yellow left arc
    canvas.drawArc(
      rect,
      _deg(140),
      _deg(80),
      false,
      arcPaint(const Color(0xFFFBBC05)),
    );
    // Green bottom arc
    canvas.drawArc(
      rect,
      _deg(45),
      _deg(95),
      false,
      arcPaint(const Color(0xFF34A853)),
    );
    // Blue right arc + crossbar
    canvas.drawArc(
      rect,
      _deg(-10),
      _deg(55),
      false,
      arcPaint(const Color(0xFF4285F4)),
    );
    canvas.drawRect(
      Rect.fromLTWH(
        center.dx - strokeWidth * 0.1,
        center.dy - strokeWidth * 0.48,
        radius + strokeWidth * 0.56,
        strokeWidth * 0.96,
      ),
      Paint()..color = const Color(0xFF4285F4),
    );
  }

  double _deg(double d) => d * math.pi / 180;

  @override
  bool shouldRepaint(covariant CustomPainter oldDelegate) => false;
}
