import 'dart:async';

import 'package:dio/dio.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/models/nemo_models.dart';
import 'package:nemo_app/core/network/api_client.dart';
import 'package:nemo_app/core/network/ws_client.dart';
import 'package:nemo_app/core/providers/app_providers.dart';
import 'package:nemo_app/core/storage/token_storage.dart';
import 'package:nemo_app/core/theme/nemo_theme.dart';
import 'package:nemo_app/features/auth/auth_controller.dart';
import 'package:nemo_app/features/dashboard/dashboard_screen.dart';
import 'package:nemo_app/features/pairing/device_controller.dart';
import 'package:nemo_app/features/quick_start/quick_start_controller.dart';
import 'package:nemo_app/features/quick_start/quick_start_illustration.dart';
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

class _Auth extends AuthController {
  _Auth(NemoApiClient api) : super(api: api, storage: TokenStorage()) {
    state = const AuthState(
      status: AuthStatus.authenticated,
      user: NemoUser(
          id: 'owner-fixture',
          email: 'owner@fixture.test',
          displayName: 'Owner'),
    );
  }

  @override
  Future<void> restoreSession() async {}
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

  void select(QuickStartScope scope, bool online, {bool quickStart = true}) {
    state = DeviceState(
      devices: [
        NemoDevice(
            deviceId: scope.deviceId,
            name: 'Nemo',
            ownershipVersion: scope.ownershipVersion,
            quickStartEnabled: quickStart,
            online: online)
      ],
      activeDeviceId: scope.deviceId,
      ready: online,
      telemetry: online
          ? const {'voice_state': 'idle', 'sd_mounted': true, 'batt': 82}
          : const {},
    );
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
      quickStartRequests++;
      if (revoked) {
        handler.reject(DioException.badResponse(
          statusCode: 404,
          requestOptions: options,
          response: Response(requestOptions: options, statusCode: 404),
        ));
        return;
      }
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
          'conversation': conversations[id] ?? false,
          'voice': heard[id] ?? false,
          'explored': explored[id] ?? false,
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
  bool revoked = false;
  int quickStartRequests = 0;
  final hidden = <String, bool>{};
  final profiles = <String, String>{
    _first.deviceId: 'deskbot',
    _second.deviceId: 'deskbot'
  };
  final explored = <String, bool>{};
  final conversations = <String, bool>{};
  final heard = <String, bool>{};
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
        authControllerProvider.overrideWith((ref) => _Auth(api)),
      ];
}

Future<void> _tap(WidgetTester tester, Finder target) async {
  await tester.ensureVisible(target);
  await tester.tap(target);
  await tester.pumpAndSettle();
}

Future<void> _open(WidgetTester tester) => _tap(tester, find.text('Tiếp tục'));

Future<void> _dispose(WidgetTester tester, _Fixture f,
    ValueNotifier<QuickStartScope?> scope) async {
  await tester.pumpWidget(const SizedBox());
  await f.socket.stream.close();
  await f.socket.dispose();
  scope.dispose();
}

void _viewport(WidgetTester tester, Size size) {
  tester.view.devicePixelRatio = 1;
  tester.view.physicalSize = size;
  addTearDown(tester.view.resetPhysicalSize);
  addTearDown(tester.view.resetDevicePixelRatio);
}

Widget _screen(ValueNotifier<QuickStartScope?> scope,
        {bool reduceMotion = false,
        double scale = 1,
        bool dashboard = false}) =>
    MaterialApp(
      theme: NemoTheme.studio(),
      builder: (context, child) => MediaQuery(
        data: MediaQuery.of(context).copyWith(
          disableAnimations: reduceMotion,
          textScaler: TextScaler.linear(scale),
        ),
        child: child!,
      ),
      home: Scaffold(
        body: dashboard
            ? const DashboardScreen()
            : ListView(
                padding: const EdgeInsets.all(16),
                children: [
                  ValueListenableBuilder(
                    valueListenable: scope,
                    builder: (_, selected, __) => QuickStartSection(
                      key: ValueKey(selected),
                      scope: selected,
                      hasDevices: selected != null,
                    ),
                  )
                ],
              ),
      ),
    );

void main() {
  testWidgets(
      'Default off keeps v1.1.1 read-only guide and revocation degrades safely without old dashboard',
      (tester) async {
    final f = _Fixture();
    final scope = ValueNotifier<QuickStartScope?>(_first);
    _viewport(tester, const Size(390, 844));
    f.device.select(_first, true, quickStart: false);
    await tester.pumpWidget(ProviderScope(
      overrides: f.overrides,
      child: _screen(scope, reduceMotion: true, dashboard: true),
    ));
    await tester.pumpAndSettle();
    expect(find.text('Khám phá Nemo'), findsOneWidget);
    expect(find.text('Hướng dẫn'), findsOneWidget);
    expect(find.text('Xem hướng dẫn'), findsOneWidget);
    expect(find.text('Thông báo & nhạc'), findsNothing);
    expect(f.quickStartRequests, 0);

    await _tap(tester, find.text('Xem hướng dẫn'));
    expect(find.byType(BottomSheet), findsOneWidget);
    expect(find.text('Thử ngay'), findsNothing);
    await _tap(tester, find.byTooltip('Đóng hướng dẫn'));

    f.device.select(_first, true);
    await tester.pumpAndSettle();
    await _open(tester);
    expect(find.byType(BottomSheet), findsOneWidget);
    f.revoked = true;
    f.event('quick_start_changed');
    await tester.pumpAndSettle();
    expect(find.byType(BottomSheet), findsNothing);
    // Stays on v1.1.1 Overview in read-only guide mode; never falls back.
    expect(find.text('Khám phá Nemo'), findsOneWidget);
    expect(find.text('Hướng dẫn'), findsOneWidget);
    expect(find.text('Xem hướng dẫn'), findsOneWidget);
    expect(f.device.commands, isEmpty);
    await _dispose(tester, f, scope);
  });

  for (final (width, height) in [
    (320.0, 720.0),
    (390.0, 844.0),
    (768.0, 1000.0),
    (1440.0, 1000.0)
  ]) {
    testWidgets('Guide fits ${width.toInt()} px at text scale 1.35',
        (tester) async {
      final f = _Fixture();
      final scope = ValueNotifier<QuickStartScope?>(_first);
      _viewport(tester, Size(width, height));
      await tester.pumpWidget(ProviderScope(
          overrides: f.overrides,
          child: _screen(scope,
              reduceMotion: true, scale: 1.35, dashboard: true)));
      await tester.pumpAndSettle();
      expect(find.text('Khám phá Nemo'), findsOneWidget);
      expect(find.text('Chạy kịch bản'), findsOneWidget);
      // Utilities must NOT appear as rows on Overview (standard v1.0 §3).
      expect(find.text('Thông báo & nhạc'), findsNothing);
      expect(find.text('Cập nhật firmware'), findsNothing);
      final stop = find.ancestor(
          of: find.byTooltip('Dừng kịch bản'),
          matching: find.byType(IconButton));
      expect(tester.getSize(stop).shortestSide, greaterThanOrEqualTo(48));
      expect(find.text('2/5'), findsOneWidget);
      expect(find.byType(QuickStartIllustration), findsNothing);
      final continueButton = find.ancestor(
          of: find.text('Tiếp tục'), matching: find.byType(TextButton));
      expect(tester.getSize(continueButton).height, greaterThanOrEqualTo(48));
      await _open(tester);
      expect(find.byType(width < 600 ? BottomSheet : Dialog), findsOneWidget);
      expect(find.text('Hội thoại đầu tiên'), findsOneWidget);
      expect(find.byType(QuickStartIllustration), findsOneWidget);
      expect(tester.getSize(find.byType(QuickStartIllustration)).height,
          greaterThanOrEqualTo(150));
      for (final tooltip in [
        'Đóng hướng dẫn',
        'Sao chép câu mẫu',
        'Câu mẫu khác',
        'Bước trước',
        'Bước sau'
      ]) {
        final iconButton = find.ancestor(
            of: find.byTooltip(tooltip), matching: find.byType(IconButton));
        expect(
            tester.getSize(iconButton).shortestSide, greaterThanOrEqualTo(48),
            reason: tooltip);
      }
      expect(tester.hasRunningAnimations, false);
      expect(tester.takeException(), isNull);
      expect(f.device.commands, isEmpty);
      await _dispose(tester, f, scope);
    });
  }

  testWidgets('Illustration runs once for 2.8 seconds', (tester) async {
    await tester.pumpWidget(const MaterialApp(
      home: Center(
          child: QuickStartIllustration(
              gesture: QuickStartGesture.swipe, play: 0)),
    ));
    await tester.pump();
    expect(tester.hasRunningAnimations, isTrue);
    await tester.pump(const Duration(milliseconds: 2700));
    expect(tester.hasRunningAnimations, isTrue);
    await tester.pump(const Duration(milliseconds: 150));
    expect(tester.hasRunningAnimations, isFalse);
    expect(tester.takeException(), isNull);
  });

  testWidgets(
      'Copy never sends a command and uninstrumented gestures only teach',
      (tester) async {
    final f = _Fixture();
    final scope = ValueNotifier<QuickStartScope?>(_first);
    String? clipboard;
    final messenger =
        TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger;
    messenger.setMockMethodCallHandler(SystemChannels.platform, (call) async {
      if (call.method == 'Clipboard.setData')
        clipboard = call.arguments['text'] as String;
      return null;
    });
    addTearDown(() =>
        messenger.setMockMethodCallHandler(SystemChannels.platform, null));
    _viewport(tester, const Size(320, 720));
    await tester.pumpWidget(ProviderScope(
        overrides: f.overrides,
        child: _screen(scope, reduceMotion: true, scale: 1.35)));
    await tester.pumpAndSettle();
    await _open(tester);
    await _tap(tester, find.byTooltip('Câu mẫu khác'));
    await _tap(tester, find.byTooltip('Sao chép câu mẫu'));
    expect(clipboard, 'Kể chuyện nhé.');
    expect(find.byTooltip('Đã sao chép'), findsOneWidget);
    await _tap(tester, find.byTooltip('Bước sau'));
    await _tap(tester, find.byTooltip('Bước sau'));
    expect(find.text('Tương tác với Nemo'), findsOneWidget);
    expect(QuickStartGesture.values.map((gesture) => gesture.label), [
      'Gọi Nemo',
      'Chạm một lần',
      'Chạm hai lần',
      'Vuốt ngang',
      'Vuốt trán',
    ]);
    for (final gesture in QuickStartGesture.values
        .where((value) => value != QuickStartGesture.voice)) {
      await _tap(tester, find.byKey(const ValueKey('quick-start-gesture')));
      await _tap(tester, find.text(gesture.label).last);
      expect(find.text('Thử ngay'), findsNothing);
      await _tap(
          tester, find.widgetWithText(FilledButton, 'Xem cách làm'));
      expect(find.text(gesture.reaction), findsOneWidget);
      expect(find.text('Nemo đã nghe thấy bạn.'), findsNothing);
    }
    expect(f.device.commands, isEmpty);
    expect(tester.takeException(), isNull);
    await _dispose(tester, f, scope);
  });

  testWidgets(
      'Offline, timeout, reconnect and robot switch require a fresh event',
      (tester) async {
    final f = _Fixture();
    final scope = ValueNotifier<QuickStartScope?>(_first);
    _viewport(tester, const Size(390, 844));
    await tester.pumpWidget(
        ProviderScope(overrides: f.overrides, child: _screen(scope)));
    await tester.pumpAndSettle();
    await _open(tester);
    await _tap(tester, find.text('Thử ngay'));
    final firstId = f.device.trialId;
    f.event('quick_start_confirmed', id: 'previous');
    await tester.pump(const Duration(seconds: 20));
    expect(find.textContaining('Chưa nhận được giọng nói'), findsOneWidget);
    f.event('quick_start_confirmed', id: firstId);
    await tester.pump();
    expect(find.text('Nemo đã nghe thấy bạn.'), findsNothing);

    await _tap(tester, find.text('Thử ngay'));
    final disconnectedId = f.device.trialId;
    f.device.select(_first, false);
    await tester.pumpAndSettle();
    expect(find.text('Nemo đang ngoại tuyến.'), findsOneWidget);
    expect(find.text('Thử ngay'), findsNothing);
    expect(
        find.widgetWithText(FilledButton, 'Xem cách làm'), findsOneWidget);
    f.event('quick_start_confirmed', id: disconnectedId);
    f.device.select(_first, true);
    await tester.pumpAndSettle();
    expect(find.textContaining('Đã kết nối lại'), findsOneWidget);

    await _tap(tester, find.text('Thử ngay'));
    final switchedId = f.device.trialId;
    f.device.select(_second, true);
    scope.value = _second;
    await tester.pumpAndSettle();
    expect(find.byType(BottomSheet), findsNothing);
    await _open(tester);
    f.event('quick_start_confirmed', id: switchedId);
    await tester.pumpAndSettle();
    expect(find.text('Nemo đã nghe thấy bạn.'), findsNothing);

    await _tap(tester, find.text('Thử ngay'));
    f.explored[_second.deviceId] = true;
    f.event('quick_start_confirmed', scope: _second, id: f.device.trialId);
    await tester.pumpAndSettle();
    expect(find.text('Nemo đã nghe thấy bạn.'), findsOneWidget);
    await _dispose(tester, f, scope);
  });

  testWidgets('Hide syncs by robot and a completed guide collapses to one row',
      (tester) async {
    final f = _Fixture();
    final scope = ValueNotifier<QuickStartScope?>(_first);
    _viewport(tester, const Size(1440, 950));
    await tester.pumpWidget(
        ProviderScope(overrides: f.overrides, child: _screen(scope)));
    await tester.pumpAndSettle();
    await _open(tester);
    await _tap(tester, find.byTooltip('Tùy chọn hướng dẫn'));
    await _tap(tester, find.text('Ẩn hướng dẫn'));
    expect(find.text('Mở lại'), findsOneWidget);
    expect(find.text('Tiếp tục'), findsNothing);
    f.hidden[_first.deviceId] = false;
    f.event('quick_start_changed');
    await tester.pumpAndSettle();
    expect(find.text('Tiếp tục'), findsOneWidget);

    f.hidden[_second.deviceId] = true;
    f.event('quick_start_changed', scope: _second);
    await tester.pumpAndSettle();
    expect(find.text('Mở lại'), findsNothing);
    f.device.select(_second, true);
    scope.value = _second;
    await tester.pumpAndSettle();
    await _tap(tester, find.text('Mở lại'));
    expect(f.hidden[_second.deviceId], false);
    await _open(tester);
    f.heard[_second.deviceId] = true;
    f.conversations[_second.deviceId] = true;
    f.explored[_second.deviceId] = true;
    f.event('quick_start_changed', scope: _second);
    await tester.pumpAndSettle();
    expect(find.text('5/5'), findsOneWidget);
    await _tap(tester, find.byTooltip('Đóng hướng dẫn'));
    expect(find.text('Đã xong 5/5'), findsOneWidget);
    expect(find.text('Khám phá lại'), findsOneWidget);
    expect(find.text('Tiếp tục'), findsNothing);
    await _tap(tester, find.text('Khám phá lại'));
    expect(find.text('Tương tác với Nemo'), findsOneWidget);
    await _tap(tester, find.byKey(const ValueKey('quick-start-gesture')));
    expect(find.text('Vuốt trán'), findsOneWidget);
    f.hidden[_second.deviceId] = true;
    f.event('quick_start_changed', scope: _second);
    await tester.pumpAndSettle();
    expect(find.byType(Dialog), findsNothing);
    expect(find.text('Mở lại'), findsOneWidget);
    await _dispose(tester, f, scope);
  });
}
