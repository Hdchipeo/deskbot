import 'dart:convert';
import 'dart:js_interop';
import 'dart:js_interop_unsafe';
import 'dart:typed_data';

@JS('Audio')
external JSFunction get _audioCtor;

@JS('window')
external JSObject get _window;

JSObject? _activeAudio;

void stopWebPreviewAudio() {
  final audio = _activeAudio;
  if (audio != null) {
    try {
      audio.callMethod<JSAny?>('pause'.toJS);
    } catch (_) {}
    _activeAudio = null;
  }
  try {
    if (_window.has('speechSynthesis')) {
      final synth = _window.getProperty<JSObject>('speechSynthesis'.toJS);
      synth.callMethod<JSAny?>('cancel'.toJS);
    }
  } catch (_) {}
}

Future<bool> playWebWavBytes(Uint8List wavBytes) async {
  try {
    stopWebPreviewAudio();
    final dataUrl = 'data:audio/wav;base64,${base64Encode(wavBytes)}';
    final audio = _audioCtor.callAsConstructor<JSObject>(dataUrl.toJS);
    _activeAudio = audio;
    await audio.callMethod<JSPromise<JSAny?>>('play'.toJS).toDart;
    return true;
  } catch (_) {
    return false;
  }
}

bool isWebWavPlaying() {
  final audio = _activeAudio;
  return audio != null &&
      !audio.getProperty<JSBoolean>('paused'.toJS).toDart &&
      !audio.getProperty<JSBoolean>('ended'.toJS).toDart;
}

Future<bool> setWebWavPaused(bool paused) async {
  final audio = _activeAudio;
  if (audio == null) return false;
  try {
    if (paused) {
      audio.callMethod<JSAny?>('pause'.toJS);
    } else {
      await audio.callMethod<JSPromise<JSAny?>>('play'.toJS).toDart;
    }
    return true;
  } catch (_) {
    return false;
  }
}

Future<bool> speakWebPreview({
  required String text,
  required String language,
  required double pitch,
  required double rate,
}) async {
  try {
    stopWebPreviewAudio();
    if (!_window.has('speechSynthesis') ||
        !_window.has('SpeechSynthesisUtterance')) {
      return false;
    }
    final ctor =
        _window.getProperty<JSFunction>('SpeechSynthesisUtterance'.toJS);
    final utterance = ctor.callAsConstructor<JSObject>(text.toJS);
    utterance.setProperty('lang'.toJS, language.toJS);
    utterance.setProperty('pitch'.toJS, pitch.toJS);
    utterance.setProperty('rate'.toJS, rate.toJS);
    final synth = _window.getProperty<JSObject>('speechSynthesis'.toJS);
    synth.callMethod<JSAny?>('speak'.toJS, utterance);
    return true;
  } catch (_) {
    return false;
  }
}
