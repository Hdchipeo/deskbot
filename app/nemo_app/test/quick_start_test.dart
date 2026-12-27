import 'dart:async';

import 'package:dio/dio.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/network/api_client.dart';
import 'package:nemo_app/core/network/ws_client.dart';
import 'package:nemo_app/core/providers/app_providers.dart';
import 'package:nemo_app/core/storage/token_storage.dart';
import 'package:nemo_app/features/pairing/device_controller.dart';
import 'package:nemo_app/features/quick_start/quick_start_controller.dart';
import 'package:nemo_app/features/quick_start/quick_start_section.dart';

const _first =
    (userId: 'owner-fixture', deviceId: 'fixture-nemo-a', ownershipVersion: 1);
const _second =
    (userId: 'owner-fixture', deviceId: 'fixture-nemo-b', ownershipVersion: 1);

class _Socket extends NemoWsClient {
  _Socket() : super(readAccessToken: () async => null);
  final stream = StreamController<Map<String, dynamic>>.broadcast(sync: true);
  @override
  Stream<Map<String, dynamic>> get events => stream.stream;
}

class _Device extends DeviceController {
  _Device(NemoApiClient api, NemoWsClient socket)
      : super(
            userId: _first.userId,
            api: api,
            ws: socket,
            storage: TokenStorage()) {
    select(_first, true);
  }

  final commands = <String>[];
  String? trialId;

  void select(QuickStartScope scope, bool online) {
    state = DeviceState(activeDeviceId: scope.deviceId, ready: online);
  }

  @override
  Future<Map<String, dynamic>> sendRpc(
    String cmd, {
    Map<String, dynamic> params = const {},
    Duration? timeout,
  }) async {
    commands.add(cmd);
    trialId = params['trial_id'] as String?;
    return {
      'ok': true,
      'data': {'timeout_ms': 20000}
    };
  }
}

class _Fixture {
  _Fixture() {
    device = _Device(api, socket);
    api.raw.interceptors.add(InterceptorsWrapper(onRequest: (options, handler) {
      final id = options.path.split('/')[4];
      if (options.method == 'PATCH')
        hidden[id] = options.data['hidden'] == true;
      handler.resolve(Response(requestOptions: options, data: {
        'device_id': id,
        'ownership_version': 1,
        'hidden': hidden[id] ?? false,
        'profile': profiles[id],
        'steps': {
          'paired': true,
          'wifi': profiles[id] != null,
          'explored': explored[id] ?? false
        },
      }));
    }));
  }

  final api = NemoApiClient(
    baseUrl: 'http://127.0.0.1:1',
    readAccessToken: () async => null,
    refreshAccessToken: () async => null,
  );
  final socket = _Socket();
  final hidden = <String, bool>{};
  final profiles = <String, String>{
    _first.deviceId: 'deskbot',
    _second.deviceId: 'deskbot'
  };
  final explored = <String, bool>{};
  late final _Device device;

  void event(String type, {QuickStartScope scope = _first, String? id}) {
    socket.stream.add({
      'type': type,
      'device_id': scope.deviceId,
      'ownership_version': scope.ownershipVersion,
      'trial_id': id,
    });
  }

  List<Override> get overrides => [
        apiClientProvider.overrideWithValue(api),
        wsClientProvider.overrideWithValue(socket),
        deviceControllerProvider.overrideWith((ref) => device),
      ];
}

Future<void> _tap(WidgetTester tester, String label) async {
  final target = find.text(label);
  await tester.ensureVisible(target);
  await tester.tap(target);
  await tester.pumpAndSettle();
}

Widget _screen(ValueNotifier<QuickStartScope?> scope,
        {bool reduceMotion = false}) =>
    MaterialApp(
        home: Scaffold(
            body: Builder(
      builder: (context) => MediaQuery(
        data: MediaQuery.of(context).copyWith(
            disableAnimations: reduceMotion,
            textScaler: TextScaler.linear(reduceMotion ? 1.35 : 1)),
        child: ListView(
          padding: const EdgeInsets.all(16),
          children: [
            ValueListenableBuilder(
              valueListenable: scope,
              builder: (_, selected, __) => QuickStartSection(
                  key: ValueKey(selected),
                  scope: selected,
                  hasDevices: selected != null),
            )
          ],
        ),
      ),
    )));

void main() {
  testWidgets(
      '320 px, reduced motion, guide only, and sample selection sends no commands',
      (tester) async {
    final f = _Fixture();
    final scope = ValueNotifier<QuickStartScope?>(_first);
    await tester.binding.setSurfaceSize(const Size(320, 780));
    addTearDown(() => tester.binding.setSurfaceSize(null));
    await tester.pumpWidget(ProviderScope(
        overrides: f.overrides, child: _screen(scope, reduceMotion: true)));
    await tester.pumpAndSettle();
    expect(find.text('Làm quen với Nemo'), findsOneWidget);
    await _tap(tester, 'Vuốt ngang');
    await _tap(tester, 'Thử ngay');
    expect(find.text('Nemo liếc trái và có thể chuyển kịch bản hoặc bài nhạc.'),
        findsOneWidget);
    expect(find.text('Nemo đã nghe thấy bạn.'), findsNothing);
    final phrase = find.text('Kể mình một chuyện ngắn.');
    await tester.scrollUntilVisible(phrase, 180);
    await _tap(tester, 'Kể mình một chuyện ngắn.');
    expect(find.textContaining('đợi robot lắng nghe'), findsOneWidget);
    expect(f.device.commands, isEmpty);
    expect(tester.takeException(), isNull);
    await tester.pumpWidget(const SizedBox());
    await f.socket.stream.close();
    await f.socket.dispose();
    scope.dispose();
  });

  testWidgets(
      'offline, timeout, reconnect and robot switch require a fresh matching event',
      (tester) async {
    final f = _Fixture();
    final scope = ValueNotifier<QuickStartScope?>(_first);
    await tester.binding.setSurfaceSize(const Size(390, 844));
    addTearDown(() => tester.binding.setSurfaceSize(null));
    await tester.pumpWidget(
        ProviderScope(overrides: f.overrides, child: _screen(scope)));
    await tester.pumpAndSettle();
    await _tap(tester, 'Thử ngay');
    final firstId = f.device.trialId;
    f.event('quick_start_confirmed', id: 'previous');
    await tester.pump(const Duration(seconds: 20));
    expect(find.textContaining('Chưa nhận được giọng nói'), findsOneWidget);
    f.event('quick_start_confirmed', id: firstId);
    await tester.pump();
    expect(find.text('Nemo đã nghe thấy bạn.'), findsNothing);

    await _tap(tester, 'Thử ngay');
    final disconnectedId = f.device.trialId;
    f.device.select(_first, false);
    await tester.pump();
    expect(find.text('Nemo đang ngoại tuyến.'), findsOneWidget);
    f.event('quick_start_confirmed', id: disconnectedId);
    f.device.select(_first, true);
    await tester.pumpAndSettle();
    expect(find.textContaining('Đã kết nối lại'), findsOneWidget);

    await _tap(tester, 'Thử ngay');
    final switchedId = f.device.trialId;
    f.device.select(_second, true);
    scope.value = _second;
    await tester.pumpAndSettle();
    f.event('quick_start_confirmed', id: switchedId);
    await tester.pumpAndSettle();
    expect(find.text('Nemo đã nghe thấy bạn.'), findsNothing);

    await _tap(tester, 'Thử ngay');
    f.explored[_second.deviceId] = true;
    f.event('quick_start_confirmed', scope: _second, id: f.device.trialId);
    await tester.pumpAndSettle();
    expect(find.text('Nemo đã nghe thấy bạn.'), findsOneWidget);
    await tester.pumpWidget(const SizedBox());
    await f.socket.stream.close();
    await f.socket.dispose();
    scope.dispose();
  });

  testWidgets('visibility syncs from another client and is isolated by robot',
      (tester) async {
    final f = _Fixture();
    final scope = ValueNotifier<QuickStartScope?>(_first);
    await tester.binding.setSurfaceSize(const Size(1440, 950));
    addTearDown(() => tester.binding.setSurfaceSize(null));
    await tester.pumpWidget(
        ProviderScope(overrides: f.overrides, child: _screen(scope)));
    await tester.pumpAndSettle();
    await _tap(tester, 'Ẩn');
    expect(find.text('Mở lại hướng dẫn'), findsOneWidget);
    expect(find.text('Tương tác với Nemo'), findsNothing);
    f.hidden[_first.deviceId] = false;
    f.event('quick_start_changed');
    await tester.pumpAndSettle();
    expect(find.text('Tương tác với Nemo'), findsOneWidget);

    f.hidden[_second.deviceId] = true;
    f.event('quick_start_changed', scope: _second);
    await tester.pumpAndSettle();
    expect(find.text('Mở lại hướng dẫn'), findsNothing);
    f.device.select(_second, true);
    scope.value = _second;
    await tester.pumpAndSettle();
    expect(find.text('Mở lại hướng dẫn'), findsOneWidget);
    await _tap(tester, 'Mở lại hướng dẫn');
    expect(f.hidden[_second.deviceId], false);
    await tester.pumpWidget(const SizedBox());
    await f.socket.stream.close();
    await f.socket.dispose();
    scope.dispose();
  });
}
