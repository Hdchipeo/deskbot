import 'dart:async';

import 'package:dio/dio.dart';
import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/network/api_client.dart';
import 'package:nemo_app/core/network/ws_client.dart';
import 'package:nemo_app/features/customize/voice_studio_api.dart';
import 'package:nemo_app/features/customize/voice_studio_panel.dart';

class StudioFixture extends VoiceStudioApi {
  StudioFixture()
      : super(NemoApiClient(
            readAccessToken: () async => null,
            refreshAccessToken: () async => null));
  int version = 1;
  int epoch = 1;
  String? selected;
  String? ackHash;
  bool forbidden = false;
  final List<Map<String, dynamic>> writes = [];

  @override
  Future<List<VoiceStudioPreset>> catalog(CancelToken token) async => [
        VoiceStudioPreset({
          'id': 'zephyr-b',
          'revision': 2,
          'label': 'Zephyr B',
          'voice': 'Zephyr',
          'language': 'vi-VN',
          'dsp_profile': 'zephyr-38-8-p2-f103-v1'
        }),
      ];

  @override
  Future<VoiceStudioConfig> read(String device, CancelToken token) async {
    if (forbidden) throw failure(403);
    return VoiceStudioConfig({
      'config_version': version,
      'sound_preset_id': selected,
      'desired': {
        'ownership_epoch': epoch,
        'preset_id': selected,
        'revision': selected == null ? null : 2,
        'snapshot_hash': 'version-$version'
      },
      'applied': ackHash == null
          ? null
          : {
              'is_current': true,
              'snapshot_hash': ackHash,
              'preset_id': selected,
              'revision': 2,
              'status': 'applied'
            },
    });
  }

  DioException failure(int status) {
    final options = RequestOptions();
    return DioException(
        requestOptions: options,
        response: Response(requestOptions: options, statusCode: status));
  }

  @override
  Future<void> save(
      String device, Map<String, dynamic> patch, CancelToken token) async {
    writes.add(patch);
    if (patch['expected_config_version'] != version) throw failure(409);
    selected = patch['sound_preset_id'] as String?;
    version++;
  }
}

class StudioSocket extends NemoWsClient {
  StudioSocket() : super(readAccessToken: () async => null);
  final live = StreamController<Map<String, dynamic>>.broadcast();
  @override
  Stream<Map<String, dynamic>> get events => live.stream;
}

void main() {
  testWidgets('stale save preserves draft; only a matching ACK is Applied',
      (tester) async {
    final api = StudioFixture();
    final ws = StudioSocket();
    await tester.pumpWidget(MaterialApp(
        home: Scaffold(
            body: SingleChildScrollView(
      child:
          VoiceStudioPanel(deviceId: 'robot-a', api: api, ws: ws, online: true),
    ))));
    await tester.pumpAndSettle();
    expect(find.text('Đang chờ · Pending'), findsOneWidget);
    await tester.tap(find.byKey(const ValueKey('voice-studio-preset')));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Zephyr B · r2').last);
    await tester.pumpAndSettle();
    api.version = 2;
    await tester.tap(find.text('Áp dụng'));
    await tester.pumpAndSettle();
    expect(api.writes.single,
        {'expected_config_version': 1, 'sound_preset_id': 'zephyr-b'});
    expect(find.textContaining('bấm Áp dụng lại'), findsOneWidget);
    expect(find.text('Zephyr B · r2'), findsOneWidget);
    await tester.tap(find.text('Áp dụng'));
    await tester.pumpAndSettle();
    expect(api.writes.last,
        {'expected_config_version': 2, 'sound_preset_id': 'zephyr-b'});
    expect(find.text('Đang chờ · Pending'), findsOneWidget);
    api.ackHash = 'version-2';
    ws.live.add({
      'type': 'voice_config_updated',
      'device_id': 'robot-a',
      'ownership_epoch': 1
    });
    await tester.pumpAndSettle();
    expect(find.text('Đang chờ · Pending'), findsOneWidget);
    api.ackHash = 'version-3';
    ws.live.add({
      'type': 'voice_config_updated',
      'device_id': 'robot-a',
      'ownership_epoch': 1
    });
    await tester.pumpAndSettle();
    expect(find.text('Đã áp dụng · Applied'), findsOneWidget);
    api.forbidden = true;
    ws.live.add({
      'type': 'voice_config_updated',
      'device_id': 'robot-a',
      'ownership_epoch': 2
    });
    await tester.pumpAndSettle();
    expect(find.text('Đã áp dụng · Applied'), findsNothing);
    expect(find.text('Zephyr B · r2'), findsNothing);
    await tester.pumpWidget(const SizedBox());
    await ws.live.close();
    await ws.dispose();
  });
}
