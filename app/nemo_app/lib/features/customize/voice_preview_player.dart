import 'package:dio/dio.dart';
import 'package:flutter/foundation.dart';
import 'package:flutter/services.dart';

import '../../core/network/api_client.dart';
import 'web_audio_helper_stub.dart'
    if (dart.library.js_interop) 'web_audio_helper_web.dart';

class VoicePreviewResult {
  const VoicePreviewResult({
    required this.ok,
    this.usedFallback = false,
    this.message,
  });

  final bool ok;
  final bool usedFallback;
  final String? message;
}

class VoicePreviewPlayer {
  VoicePreviewPlayer();

  static const MethodChannel _channel =
      MethodChannel('store.chotdiy.nemo/phone_bridge');

  final Map<String, Uint8List> _wavCache = {};

  static ({double pitch, double iosRate, double androidRate}) _profileFor(
    String voice,
  ) {
    switch (voice) {
      case 'Puck':
        return (pitch: 1.12, iosRate: 0.52, androidRate: 1.06);
      case 'Aoede':
        return (pitch: 1.24, iosRate: 0.48, androidRate: 0.96);
      case 'Kore':
        return (pitch: 1.18, iosRate: 0.50, androidRate: 1.00);
      case 'Charon':
        return (pitch: 0.84, iosRate: 0.47, androidRate: 0.92);
      case 'Fenrir':
        return (pitch: 0.78, iosRate: 0.50, androidRate: 0.98);
      default:
        return (pitch: 1.02, iosRate: 0.50, androidRate: 1.00);
    }
  }

  static String sampleTextFor(String language) {
    return language == 'en-US'
        ? 'Hello! I am Nemo, your friendly desk robot.'
        : 'Xin chào! Mình là Nemo, trợ lý robot để bàn của bạn.';
  }

  Future<VoicePreviewResult> play({
    required NemoApiClient? api,
    required String voice,
    required String language,
    bool allowFallback = true,
  }) async {
    final cacheKey = '${voice}_$language';
    Uint8List? wavBytes = _wavCache[cacheKey];

    if (wavBytes == null && api != null) {
      try {
        final resp = await api.raw.get<List<int>>(
          '/api/v1/voice/preview',
          queryParameters: {'voice': voice, 'language': language},
          options: Options(
            responseType: ResponseType.bytes,
            receiveTimeout: const Duration(seconds: 12),
          ),
        );
        final raw = resp.data;
        if (resp.statusCode == 200 &&
            raw != null &&
            raw.length >= 44 &&
            raw[0] == 0x52 &&
            raw[1] == 0x49 &&
            raw[2] == 0x46 &&
            raw[3] == 0x46) {
          wavBytes = Uint8List.fromList(raw);
          _wavCache[cacheKey] = wavBytes;
        }
      } catch (_) {
        // Fall through cleanly to local native TTS preview.
      }
    }

    if (wavBytes != null) {
      if (kIsWeb) {
        final played = await playWebWavBytes(wavBytes);
        if (played) {
          return const VoicePreviewResult(ok: true, usedFallback: false);
        }
      } else {
        try {
          await _channel.invokeMethod('playAudioBytes', {'bytes': wavBytes});
          return const VoicePreviewResult(ok: true, usedFallback: false);
        } catch (_) {
          // Fall through to native TTS if playback failed.
        }
      }
    }

    if (!allowFallback) {
      return const VoicePreviewResult(
        ok: false,
        message: 'Chưa phát được mẫu Gemini cho giọng này.',
      );
    }

    if (kIsWeb) {
      final profile = _profileFor(voice);
      final spoken = await speakWebPreview(
        text: sampleTextFor(language),
        language: language,
        pitch: profile.pitch,
        rate: profile.androidRate,
      );
      if (spoken) {
        return const VoicePreviewResult(
          ok: true,
          usedFallback: true,
          message: 'Đang phát giọng mẫu dự phòng trên trình duyệt',
        );
      }
      return const VoicePreviewResult(
        ok: false,
        message: 'Chưa phát được giọng nghe thử trên trình duyệt này',
      );
    }

    try {
      final profile = _profileFor(voice);
      final rate = defaultTargetPlatform == TargetPlatform.iOS
          ? profile.iosRate
          : profile.androidRate;
      await _channel.invokeMethod('speakPreview', {
        'text': sampleTextFor(language),
        'language': language,
        'pitch': profile.pitch,
        'rate': rate,
      });
      return const VoicePreviewResult(
        ok: true,
        usedFallback: true,
        message: 'Đang phát giọng mẫu dự phòng trên điện thoại',
      );
    } catch (_) {
      return const VoicePreviewResult(
        ok: false,
        message: 'Chưa phát được giọng nghe thử trên thiết bị này',
      );
    }
  }

  Future<bool> playWav(Uint8List bytes) async {
    if (kIsWeb) return playWebWavBytes(bytes);
    try {
      final played = await _channel.invokeMethod<bool>(
          'playAudioBytes', {'bytes': bytes, 'studio': true});
      return played == true;
    } catch (_) {
      return false;
    }
  }

  Future<bool> setPaused(bool paused) async {
    if (kIsWeb) return setWebWavPaused(paused);
    try {
      return await _channel
              .invokeMethod<bool>('setPreviewPaused', {'paused': paused}) ??
          false;
    } catch (_) {
      return false;
    }
  }

  Future<bool> isPlaying() async {
    if (kIsWeb) return isWebWavPlaying();
    try {
      return await _channel.invokeMethod<bool>('isPreviewPlaying') ?? false;
    } catch (_) {
      return false;
    }
  }

  Future<void> stop() async {
    if (kIsWeb) {
      stopWebPreviewAudio();
      return;
    }
    try {
      await _channel.invokeMethod('stopPreviewAudio');
    } catch (_) {}
  }
}
