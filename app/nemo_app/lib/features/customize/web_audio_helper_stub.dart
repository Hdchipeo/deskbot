import 'dart:typed_data';

Future<bool> playWebWavBytes(Uint8List wavBytes) async => false;

Future<bool> speakWebPreview({
  required String text,
  required String language,
  required double pitch,
  required double rate,
}) async =>
    false;

void stopWebPreviewAudio() {}

Future<bool> setWebWavPaused(bool paused) async => false;

bool isWebWavPlaying() => false;
