import 'dart:math' as math;

import 'package:flutter/material.dart';

import '../../core/media/deskbot_media.dart';
import '../../core/theme/nemo_theme.dart';

enum QuickStartGesture {
  voice('Gọi Nemo', 'Gọi “Nemo”, đợi robot lắng nghe rồi nói một câu.',
      'Khi nghe thấy lời bạn, Nemo chuyển sang trả lời.'),
  tap('Chạm một lần', 'Chạm nhẹ vào mắt bên trái khi Nemo rảnh.',
      'Nemo nháy mắt ở phía vừa chạm. Chạm cũng có thể đánh thức robot khi ngủ nhẹ.'),
  doubleTap('Chạm hai lần', 'Chạm hai lần nhanh vào giữa màn hình.',
      'Khi rảnh, Nemo nháy mắt và mở hội thoại.'),
  swipe('Vuốt ngang', 'Vuốt ngang từ phải sang trái khi Nemo rảnh.',
      'Nemo liếc theo hướng vuốt, rồi có thể chuyển bài hoặc kịch bản.'),
  pet('Vuốt trán', 'Vuốt chậm một đoạn ngắn trên phần trán.',
      'Mắt Nemo dịu lại và robot có thể phát tiếng rừ rừ.');

  const QuickStartGesture(this.label, this.instruction, this.reaction);
  final String label;
  final String instruction;
  final String reaction;
}

class QuickStartIllustration extends StatefulWidget {
  const QuickStartIllustration(
      {super.key, required this.gesture, required this.play});

  final QuickStartGesture gesture;
  final int play;

  @override
  State<QuickStartIllustration> createState() => _QuickStartIllustrationState();
}

class _QuickStartIllustrationState extends State<QuickStartIllustration>
    with SingleTickerProviderStateMixin {
  late final AnimationController _controller = AnimationController(
    vsync: this,
    duration: const Duration(milliseconds: 2800),
  );
  bool? _reducedMotion;

  @override
  void didChangeDependencies() {
    super.didChangeDependencies();
    final reduce = MediaQuery.disableAnimationsOf(context);
    if (reduce == _reducedMotion) return;
    if (reduce) {
      _controller.stop();
    } else {
      _controller.forward(from: 0);
    }
    _reducedMotion = reduce;
  }

  @override
  void didUpdateWidget(covariant QuickStartIllustration oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (_reducedMotion != true && widget.play != oldWidget.play) {
      _controller.forward(from: 0);
    }
  }

  @override
  void dispose() {
    _controller.dispose();
    super.dispose();
  }

  String get _assetForGesture => switch (widget.gesture) {
        QuickStartGesture.voice => DeskbotMedia.cardWakeRender,
        QuickStartGesture.tap => DeskbotMedia.cardTapRender,
        QuickStartGesture.doubleTap => DeskbotMedia.cardDoubleTapRender,
        QuickStartGesture.swipe => DeskbotMedia.cardSwipeRender,
        QuickStartGesture.pet => DeskbotMedia.cardTouchRender,
      };

  @override
  Widget build(BuildContext context) {
    final c = context.nemoColors;
    final reduced = _reducedMotion == true;
    final artwork = Image.asset(
      _assetForGesture,
      fit: BoxFit.contain,
      alignment: Alignment.center,
      excludeFromSemantics: true,
      errorBuilder: (_, __, ___) => CustomPaint(
        painter: _GesturePainter(widget.gesture, _controller, reduced),
      ),
    );
    return Semantics(
      image: true,
      label: 'Minh họa ${widget.gesture.label.toLowerCase()}',
      child: DecoratedBox(
        decoration: BoxDecoration(
          color: const Color(0xFFDCDCDE),
          borderRadius: BorderRadius.circular(16),
          border: Border.all(color: c.border),
        ),
        child: ClipRRect(
          borderRadius: BorderRadius.circular(15),
          child: SizedBox(
            height: 192,
            width: double.infinity,
            child: RepaintBoundary(
              child: reduced
                  ? artwork
                  : AnimatedBuilder(
                      animation: _controller,
                      builder: (_, child) {
                        final t = Curves.easeOutCubic
                            .transform(_controller.value.clamp(0.0, 1.0));
                        final scale = 0.96 + 0.04 * (t == 0 ? 1.0 : t);
                        return Transform.scale(scale: scale, child: child);
                      },
                      child: artwork,
                    ),
            ),
          ),
        ),
      ),
    );
  }
}

class _GesturePainter extends CustomPainter {
  _GesturePainter(this.gesture, this.animation, this.reducedMotion)
      : super(repaint: reducedMotion ? null : animation);

  final QuickStartGesture gesture;
  final Animation<double> animation;
  final bool reducedMotion;

  static const _face = Offset(151, 73);
  static const _eyeLeft = Offset(132, 73);
  static const _touchMiddle = Offset(153, 105);
  static const _swipeStart = Offset(181, 99);
  static const _swipeEnd = Offset(120, 99);
  static const _foreheadStart = Offset(133, 46);
  static const _foreheadEnd = Offset(167, 45);
  static const _orange = Color(0xFFD6500D);
  static const _classic = Color(0xFF35DCFF);

  double _between(double t, double start, double end) =>
      ((t - start) / (end - start)).clamp(0, 1).toDouble();

  double _ease(double t, double start, double end) =>
      Curves.easeInOut.transform(_between(t, start, end));

  double _peak(double t, double at, double width) =>
      1 - ((t - at).abs() / width).clamp(0, 1).toDouble();

  Paint _fill(Color color) => Paint()..color = color;

  Paint _stroke(Color color, double width) => Paint()
    ..color = color
    ..style = PaintingStyle.stroke
    ..strokeWidth = width
    ..strokeCap = StrokeCap.round
    ..strokeJoin = StrokeJoin.round;

  @override
  void paint(Canvas canvas, Size size) {
    final scale = math.min(size.width / 300, size.height / 164);
    canvas.translate(
        (size.width - 300 * scale) / 2, (size.height - 164 * scale) / 2);
    canvas.scale(scale);
    final still = reducedMotion || animation.value == 1;
    final t = still ? 0.64 : animation.value;
    _drawRobot(canvas, t);
    switch (gesture) {
      case QuickStartGesture.voice:
        _drawVoice(canvas, t);
      case QuickStartGesture.tap:
        final tip =
            _eyeLeft + const Offset(14, 22) * (1 - _ease(t, 0.03, 0.38));
        _ripple(canvas, _eyeLeft, still ? 0.55 : _between(t, 0.38, 0.80));
        _hand(canvas, tip, angle: -0.48);
      case QuickStartGesture.doubleTap:
        final gap = still ? 0.0 : 11 * _peak(t, 0.43, 0.11);
        _ripple(canvas, _touchMiddle, still ? 0.28 : _between(t, 0.29, 0.57));
        _ripple(canvas, _touchMiddle, still ? 0.65 : _between(t, 0.52, 0.84));
        _hand(canvas,
            _touchMiddle + Offset(0, gap + 17 * (1 - _ease(t, 0.02, 0.27))),
            angle: -0.55);
      case QuickStartGesture.swipe:
        final tip = Offset.lerp(_swipeStart, _swipeEnd, _ease(t, 0.17, 0.67))!;
        _arrow(canvas, _swipeStart, _swipeEnd);
        _ripple(canvas, tip, still ? 0.42 : _peak(t, 0.30, 0.13));
        _hand(canvas, tip, angle: -0.65);
      case QuickStartGesture.pet:
        final travel = _ease(t, 0.16, 0.69);
        final tip = Offset.lerp(_foreheadStart, _foreheadEnd, travel)! -
            Offset(0, 5 * math.sin(travel * math.pi));
        final trace = Path()
          ..moveTo(_foreheadStart.dx, _foreheadStart.dy)
          ..quadraticBezierTo(151, 36, _foreheadEnd.dx, _foreheadEnd.dy);
        canvas.drawPath(trace, _stroke(_orange.withValues(alpha: 0.82), 2.5));
        _chevron(canvas, _foreheadEnd, 0.24);
        _ripple(canvas, tip, still ? 0.35 : _peak(t, 0.48, 0.20));
        _hand(canvas, tip, angle: -1.37);
    }
  }

  void _drawRobot(Canvas canvas, double t) {
    canvas.drawOval(
        const Rect.fromLTWH(94, 137, 115, 12), _fill(const Color(0x180B0B0E)));
    canvas.drawRRect(
        RRect.fromRectAndRadius(
            const Rect.fromLTWH(109, 127, 84, 16), const Radius.circular(8)),
        _fill(const Color(0xFFAC3D35)));
    canvas.drawRRect(
        RRect.fromRectAndRadius(
            const Rect.fromLTWH(141, 113, 20, 20), const Radius.circular(6)),
        _fill(const Color(0xFF373737)));
    canvas.drawCircle(_face, 54, _fill(const Color(0xFFFFFCF5)));
    canvas.drawCircle(_face, 54, _stroke(const Color(0xFFCCC7C1), 1.5));
    canvas.drawCircle(_face, 46, _fill(NemoTheme.obsidian));

    final loving = gesture == QuickStartGesture.pet
        ? _ease(t, 0.26, 0.55) * (1 - _ease(t, 0.83, 0.99))
        : 0.0;
    final surprise =
        gesture == QuickStartGesture.tap ? _peak(t, 0.60, 0.23) : 0.0;
    final wink = gesture == QuickStartGesture.tap ? _peak(t, 0.63, 0.18) : 0.0;
    final blink = switch (gesture) {
      QuickStartGesture.doubleTap => _peak(t, 0.63, 0.13),
      QuickStartGesture.swipe => _peak(t, 0.75, 0.12),
      _ => 0.0,
    };
    final gaze =
        gesture == QuickStartGesture.swipe ? -10 * _ease(t, 0.33, 0.65) : 0.0;
    final listening = gesture == QuickStartGesture.voice
        ? 1.8 * _ease(t, 0.3, 0.55) * math.sin(t * math.pi * 5).abs()
        : 0.0;
    final color = Color.lerp(_classic, const Color(0xFFFF6BB5), loving)!;
    for (final (x, closing) in [
      (132.0, math.max(wink, blink)),
      (170.0, blink)
    ]) {
      final height = 23 + 7 * surprise + listening - 7 * loving;
      final visible = math.max(3.0, height * (1 - 0.93 * closing));
      final eye = Rect.fromCenter(
        center: Offset(x + gaze, 73 - 4 * loving),
        width: 17 + 2 * loving + listening,
        height: visible,
      );
      canvas.drawRRect(
          RRect.fromRectAndRadius(
              eye, Radius.circular(math.min(7, visible / 2))),
          _fill(color));
    }
  }

  void _drawVoice(Canvas canvas, double t) {
    const origin = Offset(75, 74);
    for (var index = 0; index < 3; index++) {
      final wave = math.sin((t - index * 0.10) * math.pi * 3).abs();
      canvas.drawArc(
        Rect.fromCircle(center: origin, radius: 9.0 + index * 9),
        -math.pi * 0.38,
        math.pi * 0.76,
        false,
        _stroke(_orange.withValues(alpha: 0.30 + 0.66 * wave), 2.5),
      );
    }
    canvas.drawCircle(origin, 3.2, _fill(_orange));
  }

  void _arrow(Canvas canvas, Offset from, Offset to) {
    canvas.drawLine(from, to, _stroke(_orange, 2.6));
    _chevron(canvas, to, math.atan2(to.dy - from.dy, to.dx - from.dx));
  }

  void _chevron(Canvas canvas, Offset tip, double angle) {
    canvas.save();
    canvas.translate(tip.dx, tip.dy);
    canvas.rotate(angle);
    canvas.drawPath(
        Path()
          ..moveTo(-8, -5)
          ..lineTo(0, 0)
          ..lineTo(-8, 5),
        _stroke(_orange, 2.6));
    canvas.restore();
  }

  void _ripple(Canvas canvas, Offset point, double phase) {
    canvas.drawCircle(point, 4, _fill(_orange));
    if (phase <= 0 || phase >= 1) return;
    canvas.drawCircle(point, 5 + phase * 16,
        _stroke(_orange.withValues(alpha: 0.87 * (1 - phase)), 2.2));
  }

  void _hand(Canvas canvas, Offset tip, {required double angle}) {
    canvas.save();
    canvas.translate(tip.dx, tip.dy);
    canvas.rotate(angle);
    canvas.scale(0.82);
    final path = Path()
      ..moveTo(-5, 25)
      ..lineTo(-5, 10)
      ..quadraticBezierTo(-5, 5, 0, 5)
      ..quadraticBezierTo(5, 5, 5, 10)
      ..lineTo(5, 22)
      ..quadraticBezierTo(8, 17, 13, 22)
      ..quadraticBezierTo(17, 19, 21, 24)
      ..quadraticBezierTo(27, 22, 29, 29)
      ..lineTo(27, 43)
      ..quadraticBezierTo(25, 48, 21, 51)
      ..lineTo(3, 51)
      ..quadraticBezierTo(-4, 45, -10, 36)
      ..quadraticBezierTo(-14, 29, -9, 28)
      ..quadraticBezierTo(-7, 27, -5, 30)
      ..close();
    canvas.drawPath(path, _fill(const Color(0xFFFFE1C3)));
    canvas.drawPath(path, _stroke(const Color(0xFF713819), 1.8));
    canvas.restore();
  }

  @override
  bool shouldRepaint(covariant _GesturePainter oldDelegate) =>
      gesture != oldDelegate.gesture ||
      reducedMotion != oldDelegate.reducedMotion ||
      animation != oldDelegate.animation;
}
