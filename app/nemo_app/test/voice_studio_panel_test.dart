import 'dart:async';
import 'dart:typed_data';

import 'package:dio/dio.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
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
  String? ackHash, ackPreset;
  bool degraded = false;
  final previews = <(String, bool)>[];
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
          'dsp_profile': 'zephyr-38-8-p2-f103-v1',
          'has_preview': true
        }),
        VoiceStudioPreset({
          'id': 'sadachbia-bypass',
          'revision': 2,
          'label': 'Sadachbia 06',
          'voice': 'Sadachbia',
          'language': 'vi-VN',
          'dsp_profile': 'bypass',
          'has_preview': true,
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
              'preset_id': ackPreset ?? selected,
              'revision': 2,
              'status': degraded ? 'degraded' : 'applied',
              'actual_dsp': degraded ? 'bypass' : 'zephyr-38-8-p2-f103-v1'
            },
    });
  }

  @override
  Future<Uint8List> preview(String device, VoiceStudioPreset preset,
      {required bool raw, required CancelToken token}) async {
    previews.add((preset.id, raw));
    return Uint8List(48);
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
    expect(find.text('Chờ áp dụng'), findsOneWidget);
    await tester.tap(find.byKey(const ValueKey('voice-preset-zephyr-b')));
    await tester.pumpAndSettle();
    api.version = 2;
    await tester.ensureVisible(find.text('Áp dụng'));
    await tester.tap(find.text('Áp dụng'));
    await tester.pumpAndSettle();
    expect(api.writes.single,
        {'expected_config_version': 1, 'sound_preset_id': 'zephyr-b'});
    expect(find.textContaining('bấm Áp dụng lại'), findsOneWidget);
    expect(find.text('Nemo Thân Thiện'), findsWidgets);
    await tester.ensureVisible(find.text('Áp dụng'));
    await tester.tap(find.text('Áp dụng'));
    await tester.pumpAndSettle();
    expect(api.writes.last,
        {'expected_config_version': 2, 'sound_preset_id': 'zephyr-b'});
    expect(find.text('Chờ áp dụng'), findsOneWidget);
    api.ackHash = 'version-2';
    ws.live.add({
      'type': 'voice_config_updated',
      'device_id': 'robot-a',
      'ownership_epoch': 1
    });
    await tester.pumpAndSettle();
    expect(find.text('Chờ áp dụng'), findsOneWidget);
    api.ackHash = 'version-3';
    ws.live.add({
      'type': 'voice_config_updated',
      'device_id': 'robot-a',
      'ownership_epoch': 1
    });
    await tester.pumpAndSettle();
    expect(find.text('Đã áp dụng'), findsOneWidget);
    api.degraded = true;
    ws.live.add({
      'type': 'voice_config_updated',
      'device_id': 'robot-a',
      'ownership_epoch': 1
    });
    await tester.pumpAndSettle();
    expect(find.text('Đang dùng giọng gốc'), findsOneWidget);
    expect(find.text('Revision đã lưu'), findsNothing);
    api.forbidden = true;
    ws.live.add({
      'type': 'voice_config_updated',
      'device_id': 'robot-a',
      'ownership_epoch': 2
    });
    await tester.pumpAndSettle();
    expect(find.text('Đã áp dụng'), findsNothing);
    expect(find.text('Nemo Thân Thiện'), findsNothing);
    await tester.pumpWidget(const SizedBox());
    await ws.live.close();
    await ws.dispose();
  });
  testWidgets(
      'preview is independent of selection and stops before another voice',
      (tester) async {
    final api = StudioFixture();
    final ws = StudioSocket();
    final calls = <String>[];
    const channel = MethodChannel('store.chotdiy.nemo/phone_bridge');
    final messenger =
        TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger;
    messenger.setMockMethodCallHandler(channel, (call) async {
      if (call.method != 'isPreviewPlaying') calls.add(call.method);
      return true;
    });
    addTearDown(() => messenger.setMockMethodCallHandler(channel, null));
    await tester.pumpWidget(MaterialApp(
      home: Scaffold(
          body: SingleChildScrollView(
        child: VoiceStudioPanel(
            deviceId: 'robot-a', api: api, ws: ws, online: true),
      )),
    ));
    await tester.pumpAndSettle();
    final zephyr = find.byKey(const ValueKey('voice-listen-zephyr-b'));
    final sad = find.byKey(const ValueKey('voice-listen-sadachbia-bypass'));
    await tester.tap(zephyr);
    await tester.pumpAndSettle();
    expect(calls, isEmpty);
    expect(api.previews.single, ('zephyr-b', false));
    await tester.tap(zephyr);
    await tester.pumpAndSettle();
    expect(calls, ['playAudioBytes']);
    await tester.tap(sad);
    await tester.pumpAndSettle();
    expect(calls, ['playAudioBytes', 'stopPreviewAudio']);
    expect(api.previews.last, ('sadachbia-bypass', true));
    expect(api.writes, isEmpty);
    await tester.pumpWidget(const SizedBox());
    await ws.live.close();
    await ws.dispose();
  });

  testWidgets('cards fit mobile, tablet and desktop in light and dark themes',
      (tester) async {
    final api = StudioFixture();
    final ws = StudioSocket();
    for (final width in [390.0, 768.0, 1320.0]) {
      await tester.binding.setSurfaceSize(Size(width, 1000));
      for (final brightness in Brightness.values) {
        await tester.pumpWidget(MaterialApp(
          key: ValueKey((width, brightness)),
          theme: ThemeData(brightness: brightness),
          home: Scaffold(
              body: Padding(
            padding: const EdgeInsets.all(16),
            child: SingleChildScrollView(
              child: VoiceStudioPanel(
                  deviceId: 'robot-a', api: api, ws: ws, online: false),
            ),
          )),
        ));
        await tester.pumpAndSettle();
        expect(tester.takeException(), isNull);
        expect(find.textContaining('Robot đang ngoại tuyến'), findsOneWidget);
        final first = tester
            .getTopLeft(find.byKey(const ValueKey('voice-preset-zephyr-b')));
        final second = tester.getTopLeft(
            find.byKey(const ValueKey('voice-preset-sadachbia-bypass')));
        expect(second.dy == first.dy, width >= 768);
      }
    }
    await tester.pumpWidget(const SizedBox());
    await tester.binding.setSurfaceSize(null);
    await ws.live.close();
    await ws.dispose();
  });
  testWidgets('shows the acknowledged voice separately from the queued voice',
      (tester) async {
    final api = StudioFixture()
      ..selected = 'zephyr-b'
      ..ackPreset = 'zephyr-b'
      ..ackHash = 'version-1';
    final ws = StudioSocket();
    await tester.pumpWidget(MaterialApp(
        home: Scaffold(
            body: SingleChildScrollView(
      child:
          VoiceStudioPanel(deviceId: 'robot-a', api: api, ws: ws, online: true),
    ))));
    await tester.pumpAndSettle();
    expect(find.text('Giọng hiện tại'), findsOneWidget);
    final sad = find.byKey(const ValueKey('voice-preset-sadachbia-bypass'));
    await tester.ensureVisible(sad);
    await tester.tap(sad);
    await tester.pumpAndSettle();
    expect(find.text('Chưa lưu: Nemo Điềm Tĩnh'), findsOneWidget);
    final apply = find.text('Áp dụng');
    await tester.ensureVisible(apply);
    await tester.tap(apply);
    await tester.pumpAndSettle();
    expect(find.text('Xác nhận gần nhất'), findsOneWidget);
    expect(find.text('Đang chờ: Nemo Điềm Tĩnh'), findsOneWidget);
    expect(find.text('Đã áp dụng'), findsNothing);
    expect(api.writes.single,
        {'expected_config_version': 1, 'sound_preset_id': 'sadachbia-bypass'});
    await tester.pumpWidget(const SizedBox());
    await ws.live.close();
    await ws.dispose();
  });
}
