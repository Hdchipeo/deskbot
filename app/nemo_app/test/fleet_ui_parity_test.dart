import 'dart:async';

import 'package:dio/dio.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/config/app_config.dart';
import 'package:nemo_app/core/models/nemo_models.dart';
import 'package:nemo_app/core/network/api_client.dart';
import 'package:nemo_app/core/network/ws_client.dart';
import 'package:nemo_app/core/providers/app_providers.dart';
import 'package:nemo_app/core/storage/token_storage.dart';
import 'package:nemo_app/core/theme/nemo_theme.dart';
import 'package:nemo_app/features/auth/auth_controller.dart';
import 'package:nemo_app/features/customize/customize_screen.dart';
import 'package:nemo_app/features/customize/voice_assistant_card.dart';
import 'package:nemo_app/features/customize/voice_studio_api.dart';
import 'package:nemo_app/features/customize/voice_studio_panel.dart';
import 'package:nemo_app/features/dashboard/dashboard_screen.dart';
import 'package:nemo_app/features/dashboard/nemo_home_widgets.dart';
import 'package:nemo_app/features/dashboard/standard_dashboard_screen.dart';
import 'package:nemo_app/features/pairing/device_controller.dart';
import 'package:nemo_app/features/quick_start/quick_start_illustration.dart';

class _ParitySocket extends NemoWsClient {
  _ParitySocket() : super(readAccessToken: () async => null);
  final stream = StreamController<Map<String, dynamic>>.broadcast(sync: true);
  final conn = StreamController<WsConnectionState>.broadcast(sync: true);
  @override
  Stream<Map<String, dynamic>> get events => stream.stream;
  @override
  Stream<WsConnectionState> get connectionStates => conn.stream;
}

class _ParityAuth extends AuthController {
  _ParityAuth(NemoApiClient api, String userId)
      : super(api: api, storage: TokenStorage()) {
    state = AuthState(
      status: AuthStatus.authenticated,
      user: NemoUser(id: userId, email: '$userId@fixture.test', displayName: 'Fixture'),
    );
  }
  @override
  Future<void> restoreSession() async {}
}

class _ParityDevice extends DeviceController {
  _ParityDevice(NemoApiClient api, NemoWsClient ws, String userId)
      : super(userId: userId, api: api, ws: ws, storage: TokenStorage());

  final commands = <String>[];

  void setActive(NemoDevice? dev, {bool online = true, Map<String, dynamic> telemetry = const {}}) {
    state = DeviceState(
      devices: dev == null ? const [] : [dev],
      activeDeviceId: dev?.deviceId,
      ready: dev != null && online,
      telemetry: online ? telemetry : const {},
    );
  }

  @override
  Future<Map<String, dynamic>> sendRpc(
    String cmd, {
    Map<String, dynamic> params = const {},
    Duration? timeout,
  }) async {
    commands.add(cmd);
    return {'ok': true, 'data': {'timeout_ms': 20000}};
  }
}

class _ParityHarness {
  _ParityHarness({required this.userId}) {
    device = _ParityDevice(api, socket, userId);
    api.raw.interceptors.add(InterceptorsWrapper(onRequest: (options, handler) {
      requests.add(options.path);
      if (options.path.endsWith('/quick-start')) {
        if (quickStartStatus != 200) {
          handler.reject(DioException.badResponse(
            statusCode: quickStartStatus,
            requestOptions: options,
            response: Response(requestOptions: options, statusCode: quickStartStatus),
          ));
          return;
        }
        final id = options.path.split('/')[4];
        handler.resolve(Response(requestOptions: options, data: {
          'device_id': id,
          'ownership_version': quickStartEpoch,
          'hidden': false,
          'profile': quickStartProfile,
          'steps': {
            'paired': true,
            'wifi': quickStartProfile != null,
            'conversation': quickStartConversation,
            'voice': quickStartVoice,
            'explored': false,
          },
        }));
        return;
      }
      if (options.path.contains('/voice-config/studio')) {
        handler.reject(DioException.badResponse(
          statusCode: studioStatus,
          requestOptions: options,
          response: Response(requestOptions: options, statusCode: studioStatus),
        ));
        return;
      }
      if (options.path.endsWith('/voice-config')) {
        handler.resolve(Response(requestOptions: options, data: {
          'config': {
            'device_id': options.path.split('/')[4],
            'mode': legacyVoiceMode,
            'preset': 'vi_general',
            'language': 'vi-VN',
            'voice': '',
            'idle_seconds': 20,
            'config_version': 5,
            'gateway_enabled': true,
            'daily_minutes_limit': 30,
            'voice_catalog': [''],
            'usage_today': {'used_sec': 120, 'limit_sec': 1800, 'sessions': 1},
          },
        }));
        return;
      }
      handler.resolve(Response(requestOptions: options, data: {'ok': true}));
    }));
  }

  final String userId;
  final api = NemoApiClient(
    baseUrl: 'http://127.0.0.1:1',
    readAccessToken: () async => null,
    refreshAccessToken: () async => null,
  );
  final socket = _ParitySocket();
  late final _ParityDevice device;
  final requests = <String>[];
  int quickStartStatus = 200;
  int quickStartEpoch = 1;
  String? quickStartProfile = 'deskbot';
  bool quickStartConversation = false;
  bool quickStartVoice = false;
  int studioStatus = 404;
  String legacyVoiceMode = 'xiaozhi';

  List<Override> get overrides => [
        apiClientProvider.overrideWithValue(api),
        wsClientProvider.overrideWithValue(socket),
        deviceControllerProvider.overrideWith((ref) => device),
        authControllerProvider.overrideWith((ref) => _ParityAuth(api, userId)),
      ];

  Future<void> dispose() async {
    await socket.stream.close();
    await socket.conn.close();
    await socket.dispose();
  }
}

void _setViewport(WidgetTester tester, Size size) {
  tester.view.devicePixelRatio = 1;
  tester.view.physicalSize = size;
  addTearDown(tester.view.resetPhysicalSize);
  addTearDown(tester.view.resetDevicePixelRatio);
}

Widget _app(Widget child, {ThemeData? theme}) => MaterialApp(
      theme: theme ?? NemoTheme.studio(),
      builder: (context, inner) => MediaQuery(
        data: MediaQuery.of(context).copyWith(disableAnimations: true),
        child: inner!,
      ),
      home: Scaffold(body: child),
    );

void main() {
  test('Production feature flags default to OFF for English suggestions and Graphics V2', () {
    expect(AppConfig.englishReplySuggestionsEnabled, isFalse);
    expect(AppConfig.graphicsV2ConsumerRelease, isFalse);
  });

  testWidgets('DB-004 (.30, no Studio) gets full v1.1.1 Overview even when Quick Start API returns 404/403',
      (tester) async {
    final h = _ParityHarness(userId: 'owner-db004');
    _setViewport(tester, const Size(390, 844));
    h.quickStartStatus = 404;
    h.quickStartEpoch = 3;
    h.device.setActive(
      const NemoDevice(
        deviceId: 'deskbot-04',
        name: 'Nemo 4',
        ownershipVersion: 3,
        quickStartEnabled: true,
        online: true,
      ),
      telemetry: const {'voice_state': 'idle', 'sd_mounted': true},
    );

    await tester.pumpWidget(ProviderScope(overrides: h.overrides, child: _app(const DashboardScreen())));
    await tester.pumpAndSettle();

    expect(find.byType(StandardDashboardScreen), findsNothing);
    expect(find.byType(NemoHomeHeroCard), findsOneWidget);
    expect(find.text('Khám phá Nemo'), findsOneWidget);
    expect(find.text('Hướng dẫn'), findsOneWidget);
    expect(find.text('Xem hướng dẫn'), findsOneWidget);
    expect(find.byKey(const ValueKey('discover-conversation')), findsOneWidget);
    expect(find.byKey(const ValueKey('discover-interaction')), findsOneWidget);

    await tester.tap(find.text('Xem hướng dẫn'));
    await tester.pumpAndSettle();
    expect(find.byType(BottomSheet), findsOneWidget);
    expect(find.text('Thử ngay'), findsNothing);
    await tester.tap(find.byTooltip('Bước sau'));
    await tester.pumpAndSettle();
    await tester.tap(find.byTooltip('Bước sau'));
    await tester.pumpAndSettle();
    expect(find.byType(QuickStartIllustration), findsOneWidget);
    expect(find.widgetWithText(FilledButton, 'Xem cách làm'), findsOneWidget);
    expect(h.device.commands, isEmpty);

    await tester.tap(find.byTooltip('Đóng hướng dẫn'));
    await tester.pumpAndSettle();

    // 403 ownership denial also stays on v1.1.1 read-only guide, never old dashboard.
    h.quickStartStatus = 403;
    h.device.setActive(
      const NemoDevice(
        deviceId: 'deskbot-04',
        name: 'Nemo 4',
        ownershipVersion: 4,
        quickStartEnabled: true,
        online: true,
      ),
    );
    await tester.pumpAndSettle();
    expect(find.byType(StandardDashboardScreen), findsNothing);
    expect(find.text('Hướng dẫn'), findsOneWidget);

    await tester.pumpWidget(const SizedBox());
    await h.dispose();
  });

  testWidgets('DB-002 (no claimed device) and DB-003 (.18 old firmware) render v1.1.1 parity with read-only 3D guide',
      (tester) async {
    final h = _ParityHarness(userId: 'owner-db003');
    _setViewport(tester, const Size(390, 844));
    // Unclaimed / empty device state
    h.device.setActive(null);
    await tester.pumpWidget(ProviderScope(overrides: h.overrides, child: _app(const DashboardScreen())));
    await tester.pumpAndSettle();
    expect(find.byType(StandardDashboardScreen), findsNothing);
    expect(find.byType(NemoHomeHeroCard), findsOneWidget);
    expect(find.text('Làm quen & kết nối'), findsOneWidget);

    // DB-003 on legacy firmware .18 (profile == null)
    h.quickStartStatus = 200;
    h.quickStartEpoch = 3;
    h.quickStartProfile = null;
    h.device.setActive(
      const NemoDevice(
        deviceId: 'deskbot-03',
        name: 'Nemo',
        ownershipVersion: 3,
        quickStartEnabled: true,
        online: true,
      ),
    );
    await tester.pumpAndSettle();
    expect(find.byType(StandardDashboardScreen), findsNothing);
    expect(find.text('Khám phá Nemo'), findsOneWidget);
    expect(find.text('1/5'), findsOneWidget);

    await tester.tap(find.byKey(const ValueKey('discover-interaction')));
    await tester.pumpAndSettle();
    expect(find.byType(QuickStartIllustration), findsOneWidget);
    expect(find.text('Thử ngay'), findsNothing);
    await tester.tap(find.byTooltip('Bước trước'));
    await tester.pumpAndSettle();
    await tester.tap(find.byTooltip('Bước trước'));
    await tester.pumpAndSettle();
    expect(find.text('Thử ngay'), findsNothing);
    expect(find.textContaining('Cập nhật phần mềm Nemo'), findsOneWidget);
    expect(h.device.commands, isEmpty);

    await tester.pumpWidget(const SizedBox());
    await h.dispose();
  });

  testWidgets('Device switch DB-001 <-> DB-004 and offline state isolate progress cleanly',
      (tester) async {
    final h = _ParityHarness(userId: 'owner-multi');
    _setViewport(tester, const Size(390, 844));
    h.quickStartEpoch = 1;
    h.quickStartConversation = true;
    h.quickStartVoice = true;
    h.device.setActive(
      const NemoDevice(
        deviceId: 'deskbot-01',
        name: 'Nemo 1',
        ownershipVersion: 1,
        quickStartEnabled: true,
        online: true,
      ),
    );
    await tester.pumpWidget(ProviderScope(overrides: h.overrides, child: _app(const DashboardScreen())));
    await tester.pumpAndSettle();
    expect(find.text('4/5'), findsOneWidget);

    // Switch to DB-004 offline without quickStartEnabled
    h.device.setActive(
      const NemoDevice(
        deviceId: 'deskbot-04',
        name: 'Nemo 4',
        ownershipVersion: 3,
        quickStartEnabled: false,
        online: false,
      ),
      online: false,
    );
    await tester.pumpAndSettle();
    expect(find.byType(StandardDashboardScreen), findsNothing);
    expect(find.text('Ngoại tuyến'), findsOneWidget);
    expect(find.text('Hướng dẫn'), findsOneWidget);
    expect(find.text('4/5'), findsNothing);

    await tester.pumpWidget(const SizedBox());
    await h.dispose();
  });

  testWidgets('VoiceStudioPanel 404 falls back cleanly to themed VoiceAssistantCard preserving xiaozhi in Dark Mode',
      (tester) async {
    final h = _ParityHarness(userId: 'owner-db004');
    h.studioStatus = 404;
    h.legacyVoiceMode = 'xiaozhi';
    _setViewport(tester, const Size(390, 844));

    await tester.pumpWidget(
      _app(
        SingleChildScrollView(
          child: VoiceStudioPanel(
            deviceId: 'deskbot-04',
            api: VoiceStudioApi(h.api),
            ws: h.socket,
            online: true,
          ),
        ),
        theme: NemoTheme.studioDark(),
      ),
    );
    await tester.pumpAndSettle();

    expect(find.byType(VoiceAssistantCard), findsOneWidget);
    expect(find.text('DeepSeek'), findsWidgets);
    expect(find.text('Lưu cấu hình'), findsOneWidget);
    final title = tester.widget<Text>(find.text('Trợ lý giọng nói Nemo'));
    expect(title.style?.color, NemoColors.dark.textPrimary);
    expect(tester.takeException(), isNull);

    await tester.pumpWidget(const SizedBox());
    await h.dispose();
  });

  testWidgets('CustomizeScreen renders unified VoiceAssistantCard without quota bar across devices',
      (tester) async {
    final h = _ParityHarness(userId: 'owner-db004');
    h.legacyVoiceMode = 'nemo_pilot';
    _setViewport(tester, const Size(390, 900));
    h.device.setActive(
      const NemoDevice(
        deviceId: 'deskbot-04',
        name: 'Nemo 4',
        ownershipVersion: 3,
        quickStartEnabled: true,
        online: true,
      ),
    );

    await tester.pumpWidget(
      ProviderScope(
        overrides: h.overrides,
        child: _app(const CustomizeScreen(), theme: NemoTheme.studio()),
      ),
    );
    await tester.pumpAndSettle();

    expect(find.byType(VoiceAssistantCard), findsOneWidget);
    expect(find.byType(VoiceStudioPanel), findsNothing);
    expect(find.text('Trợ lý giọng nói Nemo'), findsOneWidget);
    expect(find.textContaining('Hôm nay:'), findsNothing);
    expect(find.textContaining('Giai đoạn thử nghiệm'), findsNothing);
    expect(find.textContaining('Graphics V2'), findsNothing);

    await tester.pumpWidget(const SizedBox());
    await h.dispose();
  });
}
