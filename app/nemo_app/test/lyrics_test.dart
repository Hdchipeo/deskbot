import 'dart:convert';
import 'dart:ui' as ui;

import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/features/customize/lyrics_panel.dart';

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();
  test('PNG to 52px RGB565 little endian', () async {
    final recorder = ui.PictureRecorder();
    ui.Canvas(recorder).drawColor(const ui.Color(0xFFFF0000), ui.BlendMode.src);
    final picture = recorder.endRecording();
    final image = await picture.toImage(16, 16);
    final png = await image.toByteData(format: ui.ImageByteFormat.png);
    image.dispose();
    picture.dispose();
    final data = base64Decode(await cover565(png!.buffer.asUint8List()));
    expect(data.length, 52 * 52 * 2);
    expect(data.take(2), [0x00, 0xf8]);
    expect(data.skip(data.length - 2), [0x00, 0xf8]);
  });
}
