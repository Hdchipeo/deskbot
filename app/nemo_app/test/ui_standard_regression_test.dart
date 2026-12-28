import 'dart:async';

import 'package:dio/dio.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:flutter_secure_storage/flutter_secure_storage.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/models/nemo_models.dart';
import 'package:nemo_app/core/network/api_client.dart';
import 'package:nemo_app/core/network/ws_client.dart';
import 'package:nemo_app/core/providers/app_providers.dart';
import 'package:nemo_app/core/storage/token_storage.dart';
import 'package:nemo_app/core/theme/nemo_theme.dart';
import 'package:nemo_app/features/auth/auth_controller.dart';
import 'package:nemo_app/features/dashboard/nemo_home_widgets.dart';
import 'package:nemo_app/features/pairing/device_controller.dart';
import 'package:nemo_app/features/shell/nemo_shell_screen.dart';

const _scopeDevice = NemoDevice(
  deviceId: 'deskbot-01',
  name: 'Nemo',
  ownershipVersion: 1,
  quickStartEnabled: true,
  online: true,
);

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
        id: 'owner-db001',
        email: 'owner@fixture.test',
        displayName: 'Owner',
      ),
    );
  }
  @override
  Future<void> restoreSession() async {}
}

class _Device extends DeviceController {
  _Device(NemoApiClient api, NemoWsClient ws,
      {Map<String, dynamic> telemetry = const {}})
      : super(userId: 'owner-db001', api: api, ws: ws, storage: TokenStorage()) {
    state = DeviceState(
      devices: const [_scopeDevice],
      activeDeviceId: _scopeDevice.deviceId,
      ready: true,
      telemetry: telemetry,
    );
  }
}

NemoApiClient _mockApi() {
  final api = NemoApiClient(
    readAccessToken: () async => 'fixture-token',
    refreshAccessToken: () async => null,
  );
  api.raw.interceptors.add(InterceptorsWrapper(onRequest: (options, handler) {
    if (options.path.endsWith('/quick-start')) {
      handler.resolve(Response(
        requestOptions: options,
        statusCode: 200,
        data: {
          'device_id': 'deskbot-01',
          'ownership_version': 1,
          'hidden': false,
          'profile': 'deskbot',
          'steps': {
            'paired': true,
            'wifi': true,
            'conversation': true,
            'voice': true,
            'explored': false,
          },
        },
      ));
      return;
    }
    handler.resolve(Response(requestOptions: options, statusCode: 200, data: {}));
  }));
  return api;
}

void main() {
  test('NemoPowerStatus omits alarming 0% on USB-only boards', () {
    expect(
      NemoPowerStatus.fromTelemetry(
        const {'batt': 0, 'chg': false, 'discharging': false},
        online: true,
      ),
      isNull,
    );
    final usb = NemoPowerStatus.fromTelemetry(
      const {'batt': 0, 'ext_pwr': true},
      online: true,
    );
    expect(usb?.label, 'Nguồn USB');
    final charging = NemoPowerStatus.fromTelemetry(
      const {'batt': 0, 'chg': true},
      online: true,
    );
    expect(charging?.label, 'Đang sạc');
    final pct = NemoPowerStatus.fromTelemetry(
      const {'batt': 78, 'chg': false},
      online: true,
    );
    expect(pct?.label, '78%');
    expect(
      NemoPowerStatus.fromTelemetry(const {'batt': 78}, online: false),
      isNull,
    );
  });

  for (final width in [360.0, 390.0, 430.0, 768.0, 1280.0]) {
    for (final brightness in Brightness.values) {
      testWidgets(
        'Overview complies with standard v1.0 at ${width.toInt()}px ${brightness.name}',
        (tester) async {
          FlutterSecureStorage.setMockInitialValues({});
          await tester.binding.setSurfaceSize(Size(width, 844));
          addTearDown(() => tester.binding.setSurfaceSize(null));
          final api = _mockApi();
          final ws = _Socket();
          addTearDown(() async {
            await ws.stream.close();
            await ws.dispose();
          });

          await tester.pumpWidget(ProviderScope(
            overrides: [
              apiClientProvider.overrideWithValue(api),
              wsClientProvider.overrideWithValue(ws),
              authControllerProvider.overrideWith((_) => _Auth(api)),
              deviceControllerProvider.overrideWith(
                (_) => _Device(api, ws, telemetry: const {
                  'voice_state': 'idle',
                  'scenario': 'act_painting',
                  'batt': 0,
                  'external_power_good': true,
                  'sd_mounted': true,
                }),
              ),
            ],
            child: MaterialApp(
              theme: brightness == Brightness.light
                  ? NemoTheme.studio()
                  : NemoTheme.studioDark(),
              home: const NemoShellScreen(),
            ),
          ));
          await tester.pumpAndSettle();

          expect(tester.takeException(), isNull);
          expect(find.text('Hội thoại đang nghỉ'), findsOneWidget);
          expect(find.text('Kịch bản đang chạy'), findsOneWidget);
          expect(find.text('Vẽ tranh trên giá vẽ'), findsOneWidget);
          expect(find.text('Nguồn USB'), findsOneWidget);
          expect(find.text('0%'), findsNothing);
          expect(find.text('Khám phá Nemo'), findsOneWidget);
          expect(find.text('4/5'), findsOneWidget);
          expect(find.text('Thông báo & nhạc'), findsNothing);
          expect(find.text('Cập nhật firmware'), findsNothing);
          expect(find.text('Trò chuyện'), findsOneWidget);
          expect(find.text('Tương tác'), findsOneWidget);
          expect(find.text('Biểu cảm'), findsOneWidget);
          expect(find.text('Giọng & tính cách'), findsOneWidget);

          // Utilities stay reachable via the header overflow menu (§3).
          await tester.tap(find.byTooltip('Tài khoản và tùy chọn thiết bị'));
          await tester.pumpAndSettle();
          expect(find.text('Thông báo & nhạc'), findsOneWidget);
          expect(find.text('Cập nhật firmware'), findsOneWidget);
          expect(tester.takeException(), isNull);

          if (width == 390 && brightness == Brightness.dark) {
            await tester.tapAt(const Offset(10, 400));
            await tester.pumpAndSettle();
            await tester.tap(find.text('Tùy chỉnh'));
            await tester.pumpAndSettle();
            final soundHeading = find.text('Âm thanh & Chuyển động');
            await tester.scrollUntilVisible(
              soundHeading,
              300,
              scrollable: find.descendant(
                of: find.byType(ListView),
                matching: find.byType(Scrollable),
              ).first,
            );
            final textColor = tester.widget<Text>(soundHeading).style!.color!;
            final contrast = (textColor.computeLuminance() + 0.05) /
                (NemoColors.dark.surface.computeLuminance() + 0.05);
            expect(contrast, greaterThanOrEqualTo(4.5));
            expect(tester.takeException(), isNull);
          }
        },
      );
    }
  }

  testWidgets('Overview survives 200% text scaling at 390px without overflow',
      (tester) async {
    FlutterSecureStorage.setMockInitialValues({});
    await tester.binding.setSurfaceSize(const Size(390, 844));
    addTearDown(() => tester.binding.setSurfaceSize(null));
    final api = _mockApi();
    final ws = _Socket();
    addTearDown(() async {
      await ws.stream.close();
      await ws.dispose();
    });

    await tester.pumpWidget(ProviderScope(
      overrides: [
        apiClientProvider.overrideWithValue(api),
        wsClientProvider.overrideWithValue(ws),
        authControllerProvider.overrideWith((_) => _Auth(api)),
        deviceControllerProvider.overrideWith(
          (_) => _Device(api, ws, telemetry: const {'voice_state': 'unknown'}),
        ),
      ],
      child: MaterialApp(
        theme: NemoTheme.studio(),
        home: const MediaQuery(
          data: MediaQueryData(
            size: Size(390, 844),
            textScaler: TextScaler.linear(2.0),
          ),
          child: NemoShellScreen(),
        ),
      ),
    ));
    await tester.pumpAndSettle();
    expect(tester.takeException(), isNull);
    expect(find.text('Chưa rõ trạng thái hội thoại'), findsOneWidget);
    expect(find.text('Hội thoại đang nghỉ'), findsNothing);
    expect(find.text('Khám phá Nemo'), findsOneWidget);
    expect(find.text('Chạy kịch bản'), findsOneWidget);

    await tester.tap(find.text('Tùy chỉnh'));
    await tester.pumpAndSettle();
    final eyeGrid = tester.widget<GridView>(find.byType(GridView).first);
    final eyeLayout =
        eyeGrid.gridDelegate as SliverGridDelegateWithFixedCrossAxisCount;
    expect(eyeLayout.crossAxisCount, 3);
    expect(tester.takeException(), isNull);
  });
}
