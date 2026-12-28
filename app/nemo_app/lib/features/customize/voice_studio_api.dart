import 'dart:typed_data';

import 'package:dio/dio.dart';

import '../../core/network/api_client.dart';

class VoiceStudioPreset {
  VoiceStudioPreset(Map<String, dynamic> json)
      : id = json['id'] as String,
        revision = json['revision'] as int,
        label = json['label'] as String,
        voice = json['voice'] as String,
        language = json['language'] as String,
        profile = json['dsp_profile'] as String? ?? 'bypass',
        description = json['description'] as String?,
        previewVersion = json['preview_version'] as String?,
        hasPreview = json['has_preview'] == true;

  final String id, label, voice, language, profile;
  final String? description, previewVersion;
  final int revision;
  final bool hasPreview;
}

typedef VoiceConversation = ({
  String role,
  String language,
  String personality
});

VoiceConversation _conversation(Object? json) {
  final values = json is Map ? json : const {};
  return (
    role: values['role'] == 'english_practice'
        ? 'english_practice'
        : 'vi_general',
    language: values['language'] == 'en-US' ? 'en-US' : 'vi-VN',
    personality: values['personality'] as String? ?? '',
  );
}

class VoiceStudioConfig {
  VoiceStudioConfig(Map<String, dynamic> json)
      : version = json['config_version'] as int,
        mode = json['mode'] == 'xiaozhi' ? 'xiaozhi' : 'nemo_pilot',
        presetId = json['sound_preset_id'] as String?,
        pinnedRevision = json['pinned_revision'] as int?,
        override = json['dsp_override'] as String?,
        provider = json['provider'] as String?,
        conversation = _conversation(json['conversation']),
        desired = Map<String, dynamic>.from(json['desired'] as Map),
        wakeGreetingEnabled = json['wake_greeting_enabled'] == true ||
            (json['desired'] is Map &&
                (json['desired'] as Map)['wake_greeting_enabled'] == true),
        applied = json['applied'] is Map
            ? Map<String, dynamic>.from(json['applied'] as Map)
            : null;

  final int version;
  final String mode;
  final String? presetId, override, provider;
  final VoiceConversation conversation;
  final int? pinnedRevision;
  final bool wakeGreetingEnabled;
  final Map<String, dynamic> desired;
  final Map<String, dynamic>? applied;

  bool get isXiaoZhi => mode == 'xiaozhi';

  int get epoch => desired['ownership_epoch'] as int;

  bool get matchingAck =>
      mode == 'nemo_pilot' &&
      applied?['is_current'] == true &&
      applied?['ownership_epoch'] == epoch &&
      applied?['revision'] == desired['revision'] &&
      applied?['preset_id'] == desired['preset_id'] &&
      desired['snapshot_hash'] is String &&
      applied?['snapshot_hash'] == desired['snapshot_hash'];

  VoiceStudioStatus status({required bool online}) {
    if (!online || !matchingAck) return VoiceStudioStatus.pending;
    return switch (applied?['status']) {
      'applied' => VoiceStudioStatus.applied,
      'degraded' when applied?['actual_dsp'] == 'bypass' =>
        VoiceStudioStatus.original,
      _ => VoiceStudioStatus.pending,
    };
  }
}

enum VoiceStudioStatus {
  applied('Đã áp dụng'),
  pending('Chờ áp dụng'),
  original('Đang dùng giọng gốc');

  const VoiceStudioStatus(this.label);
  final String label;
}

class VoiceStudioApi {
  const VoiceStudioApi(this.client);
  final NemoApiClient client;

  String path(String device) =>
      '/api/v1/devices/${Uri.encodeComponent(device)}/voice-config/studio';

  Future<List<VoiceStudioPreset>> catalog(CancelToken token) async {
    final res = await client.raw.get<Map<String, dynamic>>(
      '/api/v1/voice/presets',
      cancelToken: token,
    );
    return (res.data!['presets'] as List)
        .whereType<Map<String, dynamic>>()
        .map(VoiceStudioPreset.new)
        .toList();
  }

  Future<VoiceStudioConfig> read(String device, CancelToken token) async {
    final res = await client.raw.get<Map<String, dynamic>>(
      path(device),
      cancelToken: token,
    );
    return VoiceStudioConfig(res.data!);
  }

  Future<void> save(
      String device, Map<String, dynamic> patch, CancelToken token) async {
    await client.raw.patch<Map<String, dynamic>>(path(device),
        data: patch, cancelToken: token);
  }

  Future<Uint8List> preview(String device, VoiceStudioPreset preset,
      {required bool raw, required CancelToken token}) async {
    final res = await client.raw.post<List<int>>(
      '${path(device)}/preview',
      cancelToken: token,
      data: {
        'preset_id': preset.id,
        'revision': preset.revision,
        'variant': raw ? 'raw' : 'processed',
        if (preset.previewVersion != null)
          'sample_version': preset.previewVersion,
      },
      options: Options(
        responseType: ResponseType.bytes,
        receiveTimeout: const Duration(seconds: 15),
      ),
    );
    final bytes = res.data;
    if (res.statusCode != 200 ||
        bytes == null ||
        bytes.length < 44 ||
        bytes.length > 512 * 1024 ||
        String.fromCharCodes(bytes.take(4)) != 'RIFF' ||
        String.fromCharCodes(bytes.skip(8).take(4)) != 'WAVE') {
      throw DioException(requestOptions: res.requestOptions, response: res);
    }
    return Uint8List.fromList(bytes);
  }
}
