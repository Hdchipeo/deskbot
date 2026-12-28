import 'dart:async';

import 'package:dio/dio.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/network/api_client.dart';
import 'package:nemo_app/core/network/ws_client.dart';
import 'package:nemo_app/core/theme/nemo_theme.dart';
import 'package:nemo_app/features/customize/voice_studio_api.dart';
import 'package:nemo_app/features/customize/voice_studio_panel.dart';

class StudioFixture extends VoiceStudioApi {
  StudioFixture()
      : super(NemoApiClient(
            readAccessToken: () async => null,
            refreshAccessToken: () async => null));
  int version = 1;
  int epoch = 1;
  int? pinnedRevision;
  String mode = 'nemo_pilot';
  String? selected;
  String? ackHash, ackPreset;
  bool wakeGreeting = false;
  bool degraded = false;
  bool withPreview = true;
  int? ackEpoch;
  Map<String, Object> conversation = {
    'role': 'vi_general',
    'language': 'vi-VN',
    'personality': ''
  };
  final previews = <(String, bool)>[];
  bool forbidden = false;
  bool readUnavailable = false;
  Completer<void>? readGate;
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
          'preview_version': withPreview ? 'test-verified-version' : null,
          'has_preview': withPreview
        }),
        VoiceStudioPreset({
          'id': 'sadachbia-bypass',
          'revision': 2,
          'label': 'Sadachbia 06',
          'voice': 'Sadachbia',
          'language': 'vi-VN',
          'dsp_profile': 'bypass',
          'preview_version': withPreview ? 'test-verified-version' : null,
          'has_preview': withPreview,
        }),
      ];

  @override
  Future<VoiceStudioConfig> read(String device, CancelToken token) async {
    if (readGate case final gate?) await gate.future;
    if (forbidden) throw failure(403);
    if (readUnavailable) throw failure(503);
    return VoiceStudioConfig({
      'config_version': version,
      'mode': mode,
      'sound_preset_id': selected,
      'pinned_revision': pinnedRevision,
      'conversation': conversation,
      'wake_greeting_enabled': wakeGreeting,
      'desired': {
        'ownership_epoch': epoch,
        'preset_id': selected,
        'revision': selected == null ? null : 2,
        'wake_greeting_enabled': wakeGreeting,
        'snapshot_hash': 'version-$version'
      },
      'applied': ackHash == null
          ? null
          : {
              'is_current': true,
              'ownership_epoch': ackEpoch ?? epoch,
              'snapshot_hash': ackHash,
              'preset_id': ackPreset ?? selected,
              'revision': ackPreset == null && selected == null ? null : 2,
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
    if (patch.containsKey('sound_preset_id')) {
      selected = patch['sound_preset_id'] as String?;
    }
    if (patch['mode'] case final String value) mode = value;
    if (patch.containsKey('pinned_revision')) {
      pinnedRevision = patch['pinned_revision'] as int?;
    }
    if (patch['conversation'] case final Map<String, Object> value) {
      conversation = value;
    }
    if (patch.containsKey('wake_greeting_enabled')) {
      wakeGreeting = patch['wake_greeting_enabled'] == true;
    }
    version++;
  }
}

class StudioSocket extends NemoWsClient {
  StudioSocket() : super(readAccessToken: () async => null);
  final live = StreamController<Map<String, dynamic>>.broadcast();
  final connections = StreamController<WsConnectionState>.broadcast();
  @override
  Stream<WsConnectionState> get connectionStates => connections.stream;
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
    expect(find.textContaining('Chờ áp dụng'), findsNothing);
    expect(find.text('Áp dụng'), findsNothing);
    final zephyrRow = find.byKey(const ValueKey('voice-preset-zephyr-b'));
    await tester.ensureVisible(zephyrRow);
    await tester.tap(zephyrRow);
    await tester.pumpAndSettle();
    api.version = 2;
    await tester.ensureVisible(find.text('Áp dụng'));
    await tester.tap(find.text('Áp dụng'));
    await tester.pumpAndSettle();
    expect(api.writes.single,
        {'expected_config_version': 1, 'sound_preset_id': 'zephyr-b'});
    expect(find.textContaining('bấm Áp dụng lại'), findsOneWidget);
    expect(find.text('Nemo Thân Thiện'), findsOneWidget);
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
    expect(find.text('Đang dùng'), findsOneWidget);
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
    expect(find.text('Đang dùng'), findsNothing);
    expect(find.text('Nemo Thân Thiện'), findsNothing);
    await tester.pumpWidget(const SizedBox());
    await ws.live.close();
    await ws.connections.close();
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
    expect(calls, ['playAudioBytes']);
    expect(api.previews.toSet(),
        {('zephyr-b', false), ('zephyr-b', true), ('sadachbia-bypass', true)});
    await tester.tap(zephyr);
    await tester.pumpAndSettle();
    await tester.tap(zephyr);
    await tester.pumpAndSettle();
    expect(calls, ['playAudioBytes', 'setPreviewPaused', 'setPreviewPaused']);
    expect(api.previews.length, 3);
    expect(find.text('Bản gốc'), findsNothing);
    await tester.tap(find.text('So sánh hai bản nghe'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Bản gốc'));
    await tester.pumpAndSettle();
    expect(calls.last, 'stopPreviewAudio');
    await tester.tap(zephyr);
    await tester.pumpAndSettle();
    expect(api.previews.length, 3);
    await tester.tap(find.text('Bản Nemo'));
    await tester.pumpAndSettle();
    await tester.tap(zephyr);
    await tester.pumpAndSettle();
    expect(api.previews.length, 3);
    await tester.tap(sad);
    await tester.pumpAndSettle();
    expect(calls.sublist(calls.length - 2),
        ['stopPreviewAudio', 'playAudioBytes']);
    expect(api.previews.length, 3);
    expect(api.writes, isEmpty);
    await tester.pumpWidget(const SizedBox());
    await ws.live.close();
    await ws.connections.close();
    await ws.dispose();
  });

  testWidgets('rows fit mobile, tablet and desktop in light and dark themes',
      (tester) async {
    final api = StudioFixture();
    final ws = StudioSocket();
    api
      ..selected = 'zephyr-b'
      ..ackHash = 'version-1';
    for (final width in [360.0, 390.0, 430.0, 768.0, 1280.0]) {
      await tester.binding.setSurfaceSize(Size(width, 1000));
      for (final brightness in Brightness.values) {
        await tester.pumpWidget(MaterialApp(
          key: ValueKey((width, brightness)),
          theme: brightness == Brightness.light
              ? NemoTheme.studio()
              : NemoTheme.studioDark(),
          home: Scaffold(
              body: Padding(
            padding: const EdgeInsets.all(16),
            child: SingleChildScrollView(
              child: MediaQuery(
                data: MediaQueryData(
                    textScaler: TextScaler.linear(width == 390 ? 2 : 1)),
                child: VoiceStudioPanel(
                    deviceId: 'robot-a', api: api, ws: ws, online: true),
              ),
            ),
          )),
        ));
        await tester.pumpAndSettle();
        expect(tester.takeException(), isNull);
        expect(find.text('Đang dùng'), findsOneWidget);
        expect(find.byType(Card), findsOneWidget);
        final card = tester.getTopLeft(find.byType(Card));
        final title = tester.getTopLeft(find.text('Giọng của Nemo'));
        expect(title - card, const Offset(16, 16));
        final first =
            tester.getRect(find.byKey(const ValueKey('voice-preset-zephyr-b')));
        final second = tester.getRect(
            find.byKey(const ValueKey('voice-preset-sadachbia-bypass')));
        final third = tester
            .getRect(find.byKey(const ValueKey('voice-preset-xiaozhi')));
        expect(first.height, greaterThanOrEqualTo(56));
        expect(second.height, greaterThanOrEqualTo(56));
        expect(third.height, greaterThanOrEqualTo(56));
        expect(second.top, closeTo(first.bottom + 1, 0.01));
        expect(third.top, closeTo(second.bottom + 1, 0.01));
        final play = find.byKey(const ValueKey('voice-listen-zephyr-b'));
        expect(tester.getSize(play).width, greaterThanOrEqualTo(48));
        expect(tester.getSize(play).height, greaterThanOrEqualTo(48));
        expect(
            tester.widget<IconButton>(play).style?.foregroundColor?.resolve({}),
            brightness == Brightness.light
                ? NemoColors.light.accentText
                : NemoColors.dark.accentText);
        // Consumer view hides technical debug fields & redundant taglines (§4).
        expect(find.text('Tùy chọn giọng'), findsNothing);
        expect(find.text('Ấm áp và gần gũi.'), findsNothing);
        expect(find.text('Nhẹ nhàng, điềm tĩnh.'), findsNothing);
      }
    }
    await tester.pumpWidget(const SizedBox());
    await tester.binding.setSurfaceSize(null);
    await ws.live.close();
    await ws.connections.close();
    await ws.dispose();
  });
  testWidgets('keeps the voice rows and disclosure still when the ACK arrives',
      (tester) async {
    final api = StudioFixture()
      ..selected = 'zephyr-b'
      ..ackPreset = 'zephyr-b'
      ..ackHash = 'version-1';
    final ws = StudioSocket();
    await tester.binding.setSurfaceSize(const Size(768, 844));
    addTearDown(() => tester.binding.setSurfaceSize(null));
    await tester.pumpWidget(MaterialApp(
        home: Scaffold(
            body: SingleChildScrollView(
      child: MediaQuery(
        data: const MediaQueryData(),
        child: VoiceStudioPanel(
            deviceId: 'robot-a', api: api, ws: ws, online: true),
      ),
    ))));
    await tester.pumpAndSettle();
    final current = find.byKey(const ValueKey('voice-preset-zephyr-b'));
    final sad = find.byKey(const ValueKey('voice-preset-sadachbia-bypass'));
    final oldStatus = find.byKey(const ValueKey('voice-row-sync-zephyr-b'));
    final newStatus =
        find.byKey(const ValueKey('voice-row-sync-sadachbia-bypass'));
    final draft =
        find.byKey(const ValueKey('voice-row-draft-sadachbia-bypass'));
    final apply = find.text('Áp dụng');
    final disclosure = find.text('Cách Nemo trò chuyện');
    Rect playBounds(String preset) =>
        tester.getRect(find.byKey(ValueKey('voice-listen-$preset')));
    void expectAligned(String preset, Finder row) {
      final play = playBounds(preset);
      final badge =
          tester.getRect(find.byKey(ValueKey('voice-row-badge-$preset')));
      expect(badge.center.dy, closeTo(play.center.dy, 0.01));
      expect(badge.center.dy, closeTo(tester.getCenter(row).dy, 0.01));
      expect(play.size, const Size.square(48));
      expect(tester.takeException(), isNull);
    }

    expect(find.text('Nemo Thân Thiện'), findsOneWidget);
    expect(find.text('Nemo Điềm Tĩnh'), findsOneWidget);
    expect(find.text('XiaoZhi (DeepSeek)'), findsOneWidget);
    expect(find.byType(Image), findsNothing);
    expect(tester.widget<Text>(oldStatus).data, 'Đang dùng');
    expectAligned('zephyr-b', current);
    expect(newStatus, findsNothing);
    expect(apply, findsNothing);
    await tester.tap(sad);
    await tester.pumpAndSettle();
    expect(draft, findsOneWidget);
    expect(tester.widget<Text>(oldStatus).data, 'Đang dùng');
    expectAligned('zephyr-b', current);
    expect(tester.getCenter(draft).dy,
        closeTo(playBounds('sadachbia-bypass').center.dy, 0.01));
    expect(find.text('Chờ áp dụng'), findsNothing);
    await tester.ensureVisible(apply);
    await tester.tap(apply);
    await tester.pumpAndSettle();
    expect(apply, findsNothing);
    expect(draft, findsNothing);
    expect(oldStatus, findsNothing);
    expect(tester.widget<Text>(newStatus).data, 'Chờ áp dụng');
    expectAligned('sadachbia-bypass', sad);
    final pendingLayout = [
      tester.getRect(current),
      tester.getRect(sad),
      tester.getRect(disclosure)
    ];
    expect(api.writes.single,
        {'expected_config_version': 1, 'sound_preset_id': 'sadachbia-bypass'});
    api.ackHash = 'version-2';
    api.ackPreset = 'sadachbia-bypass';
    ws.connections.add(WsConnectionState.connected);
    await tester.pumpAndSettle();
    expect(tester.widget<Text>(newStatus).data, 'Đang dùng');
    expectAligned('sadachbia-bypass', sad);
    expect(oldStatus, findsNothing);
    expect(find.text('Chờ áp dụng'), findsNothing);
    expect(find.byKey(const ValueKey('voice-studio-notice')), findsNothing);
    expect(apply, findsNothing);
    expect([
      tester.getRect(current),
      tester.getRect(sad),
      tester.getRect(disclosure)
    ], pendingLayout);
    // Technical diagnostics stay hidden in consumer app (§4).
    expect(find.text('Tùy chọn giọng'), findsNothing);
    expect(find.text('Revision đã lưu'), findsNothing);
    expect(find.text('Snapshot hash'), findsNothing);
    await tester.ensureVisible(disclosure);
    await tester.tap(disclosure);
    await tester.pumpAndSettle();
    final reset = find.text('Khôi phục mặc định');
    await tester.ensureVisible(reset);
    await tester.tap(reset);
    await tester.pumpAndSettle();
    await tester.ensureVisible(apply);
    await tester.tap(apply);
    await tester.pumpAndSettle();
    expect(find.text('Chờ áp dụng · Giọng mặc định'), findsOneWidget);
    expect(apply, findsNothing);
    api.ackHash = 'version-3';
    api.ackPreset = null;
    ws.connections.add(WsConnectionState.connected);
    await tester.pumpAndSettle();
    expect(find.text('Giọng mặc định · Đang dùng'), findsOneWidget);
    expect(find.text('Chờ áp dụng · Giọng mặc định'), findsNothing);
    await tester.pumpWidget(const SizedBox());
    await ws.live.close();
    await ws.connections.close();
    await ws.dispose();
  });

  testWidgets(
      'one Apply saves conversation, missing clips stay silent, and switching robots clears the draft',
      (tester) async {
    final api = StudioFixture()..withPreview = false;
    final ws = StudioSocket();
    Widget screen(String device) => MaterialApp(
            home: Scaffold(
                body: SingleChildScrollView(
          child: VoiceStudioPanel(
              key: ValueKey(device),
              deviceId: device,
              api: api,
              ws: ws,
              online: true),
        )));
    await tester.pumpWidget(screen('robot-a'));
    await tester.pumpAndSettle();
    expect(
        tester
            .widget<IconButton>(
                find.byKey(const ValueKey('voice-listen-zephyr-b')))
            .onPressed,
        isNull);
    expect(
        tester
            .widget<IconButton>(
                find.byKey(const ValueKey('voice-listen-xiaozhi')))
            .onPressed,
        isNull);
    expect(api.previews, isEmpty);
    expect(find.text('Tùy chọn giọng'), findsNothing);
    expect(find.text('Profile theo ACK'), findsNothing);
    await tester.tap(find.text('Cách Nemo trò chuyện'));
    await tester.pumpAndSettle();
    final personality = find.widgetWithText(TextField, 'Tính cách');
    await tester.ensureVisible(personality);
    await tester.enterText(personality, 'Gần gũi');
    await tester.pumpAndSettle();
    await tester.ensureVisible(find.text('Áp dụng'));
    await tester.tap(find.text('Áp dụng'));
    await tester.pumpAndSettle();
    expect(api.writes.single, {
      'expected_config_version': 1,
      'conversation': {
        'role': 'vi_general',
        'language': 'vi-VN',
        'personality': 'Gần gũi'
      },
    });
    final zephyrRow = find.byKey(const ValueKey('voice-preset-zephyr-b'));
    await tester.ensureVisible(zephyrRow);
    await tester.tap(zephyrRow);
    await tester.pumpAndSettle();
    expect(find.text('Áp dụng'), findsOneWidget);
    await tester.pumpWidget(screen('robot-b'));
    await tester.pumpAndSettle();
    expect(find.text('Áp dụng'), findsNothing);
    expect(
        find.byKey(const ValueKey('voice-row-draft-zephyr-b')), findsNothing);
    expect(api.writes, hasLength(1));
    await tester.pumpWidget(const SizedBox());
    await ws.live.close();
    await ws.connections.close();
    await ws.dispose();
  });

  testWidgets('read failure after save never restores the old Applied status',
      (tester) async {
    final api = StudioFixture()
      ..selected = 'zephyr-b'
      ..ackPreset = 'zephyr-b'
      ..ackHash = 'version-1';
    final ws = StudioSocket();
    Widget screen({required bool online}) => MaterialApp(
            home: Scaffold(
          body: SingleChildScrollView(
              child: VoiceStudioPanel(
                  deviceId: 'robot-a', api: api, ws: ws, online: online)),
        ));
    await tester.pumpWidget(screen(online: false));
    await tester.pumpAndSettle();
    expect(find.textContaining('Ngoại tuyến'), findsOneWidget);
    expect(find.text('Đang dùng'), findsNothing);
    final controls = tester.ensureSemantics();
    try {
      await expectLater(tester, meetsGuideline(androidTapTargetGuideline));
      await expectLater(tester, meetsGuideline(iOSTapTargetGuideline));
      await expectLater(tester, meetsGuideline(labeledTapTargetGuideline));
    } finally {
      controls.dispose();
    }
    await tester
        .tap(find.byKey(const ValueKey('voice-preset-sadachbia-bypass')));
    await tester.pumpAndSettle();
    api.readUnavailable = true;
    await tester.tap(find.text('Áp dụng'));
    await tester.pumpAndSettle();
    expect(api.writes.length, 1);
    expect(find.textContaining('Ngoại tuyến'), findsOneWidget);
    expect(find.text('Chờ áp dụng'), findsNothing);
    expect(find.text('Áp dụng'), findsNothing);
    expect(find.textContaining('Chưa kết nối được dịch vụ'), findsOneWidget);
    await tester.pumpWidget(screen(online: true));
    await tester.pumpAndSettle();
    expect(find.text('Đang dùng'), findsNothing);
    api.readUnavailable = false;
    ws.connections.add(WsConnectionState.connected);
    await tester.pumpAndSettle();
    expect(find.text('Chờ áp dụng'), findsOneWidget);
    expect(find.byKey(const ValueKey('voice-studio-notice')), findsNothing);
    api.ackHash = 'version-2';
    api.ackPreset = 'sadachbia-bypass';
    ws.live.add({
      'type': 'voice_config_updated',
      'device_id': 'robot-a',
      'ownership_epoch': 1
    });
    await tester.pumpAndSettle();
    expect(find.text('Đang dùng'), findsOneWidget);
    expect(find.byKey(const ValueKey('voice-studio-status')), findsNothing);
    await tester.pumpWidget(const SizedBox());
    await ws.live.close();
    await ws.connections.close();
    await ws.dispose();
  });

  testWidgets(
      'wake greeting defaults OFF, patches with version, and awaits ACK',
      (tester) async {
    final api = StudioFixture()
      ..selected = 'zephyr-b'
      ..ackPreset = 'zephyr-b'
      ..ackHash = 'version-1';
    final ws = StudioSocket();
    await tester.pumpWidget(MaterialApp(
      home: Scaffold(
        body: SingleChildScrollView(
          child: VoiceStudioPanel(
              deviceId: 'robot-a', api: api, ws: ws, online: true),
        ),
      ),
    ));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Cách Nemo trò chuyện'));
    await tester.pumpAndSettle();

    final sw = find.byKey(const ValueKey('voice-wake-greeting-switch'));
    expect(sw, findsOneWidget);
    expect(find.text('Lời chào khi đánh thức'), findsOneWidget);
    expect(tester.widget<SwitchListTile>(sw).value, isFalse);
    expect(find.text('Áp dụng'), findsNothing);

    await tester.tap(sw);
    await tester.pumpAndSettle();
    expect(tester.widget<SwitchListTile>(sw).value, isTrue);
    expect(find.text('Áp dụng'), findsOneWidget);

    await tester.ensureVisible(find.text('Áp dụng'));
    await tester.tap(find.text('Áp dụng'));
    await tester.pumpAndSettle();

    expect(api.writes.single,
        {'expected_config_version': 1, 'wake_greeting_enabled': true});
    expect(find.text('Chờ áp dụng'), findsOneWidget);

    api.ackHash = 'version-2';
    ws.live.add({
      'type': 'voice_config_updated',
      'device_id': 'robot-a',
      'ownership_epoch': 1
    });
    await tester.pumpAndSettle();
    expect(find.text('Đang dùng'), findsOneWidget);

    // Switching device resets state cleanly.
    api.wakeGreeting = false;
    await tester.pumpWidget(MaterialApp(
      home: Scaffold(
        body: SingleChildScrollView(
          child: VoiceStudioPanel(
              key: const ValueKey('robot-b'),
              deviceId: 'robot-b',
              api: api,
              ws: ws,
              online: true),
        ),
      ),
    ));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Cách Nemo trò chuyện'));
    await tester.pumpAndSettle();
    expect(tester.widget<SwitchListTile>(sw).value, isFalse);

    await tester.pumpWidget(const SizedBox());
    await ws.live.close();
    await ws.connections.close();
    await ws.dispose();
  });

  testWidgets('explicit XiaoZhi choice persists mode without fake preview',
      (tester) async {
    final api = StudioFixture()
      ..selected = 'zephyr-b'
      ..ackPreset = 'zephyr-b'
      ..ackHash = 'version-1';
    final ws = StudioSocket();
    await tester.pumpWidget(MaterialApp(
      theme: NemoTheme.studio(),
      home: Scaffold(
        body: SingleChildScrollView(
          child: VoiceStudioPanel(
              deviceId: 'robot-a', api: api, ws: ws, online: true),
        ),
      ),
    ));
    await tester.pumpAndSettle();
    expect(find.text('XiaoZhi (DeepSeek)'), findsOneWidget);
    expect(
        tester
            .widget<IconButton>(
                find.byKey(const ValueKey('voice-listen-xiaozhi')))
            .onPressed,
        isNull);

    await tester.tap(find.byKey(const ValueKey('voice-preset-sadachbia-bypass')));
    await tester.pumpAndSettle();
    await tester.tap(find.byKey(const ValueKey('voice-preset-xiaozhi')));
    await tester.pumpAndSettle();
    expect(
        find.byKey(const ValueKey('voice-row-draft-xiaozhi')), findsOneWidget);
    await tester.tap(find.text('Áp dụng'));
    await tester.pumpAndSettle();
    expect(api.writes.single, {'expected_config_version': 1, 'mode': 'xiaozhi'});
    expect(find.text('Đang dùng'), findsNothing);
    await tester.tap(find.byKey(const ValueKey('voice-preset-zephyr-b')));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Áp dụng'));
    await tester.pumpAndSettle();
    expect(api.writes.last, {'expected_config_version': 2, 'mode': 'nemo_pilot'});
    expect(find.text('Chờ áp dụng'), findsOneWidget);

    await tester.pumpWidget(const SizedBox());
    await ws.live.close();
    await ws.connections.close();
    await ws.dispose();
  });

  testWidgets('switching back to the saved preset clears the draft and preserves its pin',
      (tester) async {
    final api = StudioFixture()
      ..selected = 'zephyr-b'
      ..pinnedRevision = 2
      ..ackHash = 'version-1';
    final ws = StudioSocket();
    await tester.pumpWidget(MaterialApp(
      home: Scaffold(
        body: VoiceStudioPanel(deviceId: 'robot-a', api: api, ws: ws, online: true),
      ),
    ));
    await tester.pumpAndSettle();
    await tester.tap(find.byKey(const ValueKey('voice-preset-sadachbia-bypass')));
    await tester.pumpAndSettle();
    expect(find.text('Áp dụng'), findsOneWidget);
    await tester.tap(find.byKey(const ValueKey('voice-preset-zephyr-b')));
    await tester.pumpAndSettle();
    expect(find.text('Áp dụng'), findsNothing);
    expect(find.text('Đang dùng'), findsOneWidget);
    expect(api.writes, isEmpty);
    await tester.pumpWidget(const SizedBox());
    await ws.live.close();
    await ws.connections.close();
    await ws.dispose();
  });

  testWidgets('reconnect waits for a fresh read before confirming the voice',
      (tester) async {
    final api = StudioFixture()
      ..selected = 'zephyr-b'
      ..ackHash = 'version-1';
    final ws = StudioSocket();
    Widget screen(bool online) => MaterialApp(
      home: Scaffold(
        body: VoiceStudioPanel(deviceId: 'robot-a', api: api, ws: ws, online: online),
      ),
    );
    await tester.pumpWidget(screen(true));
    await tester.pumpAndSettle();
    expect(find.text('Đang dùng'), findsOneWidget);

    await tester.pumpWidget(screen(false));
    await tester.pumpAndSettle();
    expect(find.textContaining('Xác nhận gần nhất'), findsOneWidget);
    expect(find.text('Đang dùng'), findsNothing);

    final gate = Completer<void>();
    api.readGate = gate;
    await tester.pumpWidget(screen(true));
    await tester.pump();
    expect(find.text('Đang dùng'), findsNothing);
    expect(find.text('Chờ áp dụng'), findsOneWidget);
    api.version++;
    gate.complete();
    await tester.pumpAndSettle();
    expect(find.text('Đang dùng'), findsNothing);
    expect(find.text('Chờ áp dụng'), findsOneWidget);
    await tester.pumpWidget(const SizedBox());
    await ws.live.close();
    await ws.connections.close();
    await ws.dispose();
  });
}
