import 'dart:async';

import 'package:dio/dio.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:flutter_secure_storage/flutter_secure_storage.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/media/deskbot_media.dart';
import 'package:nemo_app/core/models/nemo_models.dart';
import 'package:nemo_app/core/network/api_client.dart';
import 'package:nemo_app/core/network/ws_client.dart';
import 'package:nemo_app/core/providers/app_providers.dart';
import 'package:nemo_app/core/storage/token_storage.dart';
import 'package:nemo_app/core/theme/nemo_theme.dart';
import 'package:nemo_app/features/auth/auth_controller.dart';
import 'package:nemo_app/features/dashboard/dashboard_screen.dart';
import 'package:nemo_app/features/dashboard/nemo_home_widgets.dart';
import 'package:nemo_app/features/pairing/device_controller.dart';

const _dev = NemoDevice(
  deviceId: 'deskbot-p4-fixture',
  name: 'Nemo',
  ownershipVersion: 1,
  quickStartEnabled: true,
  online: true,
);

class _FakeWs extends NemoWsClient {
  _FakeWs() : super(readAccessToken: () async => null);
  final _ctrl = StreamController<Map<String, dynamic>>.broadcast(sync: true);
  @override
  Stream<Map<String, dynamic>> get events => _ctrl.stream;
}

class _FakeAuth extends AuthController {
  _FakeAuth(NemoApiClient api) : super(api: api, storage: TokenStorage()) {
    state = const AuthState(
      status: AuthStatus.authenticated,
      user: NemoUser(
        id: 'owner-p4',
        email: 'owner@fixture.test',
        displayName: 'Fixture Owner',
      ),
    );
  }
  @override
  Future<void> restoreSession() async {}
}

class _FakeDevice extends DeviceController {
  _FakeDevice(NemoApiClient api, NemoWsClient ws)
      : super(userId: 'owner-p4', api: api, ws: ws, storage: TokenStorage()) {
    state = const DeviceState(
      devices: [_dev],
      activeDeviceId: 'deskbot-p4-fixture',
      ready: true,
      telemetry: {'ext_pwr': true, 'scenario': 'idle'},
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
          'device_id': 'deskbot-p4-fixture',
          'ownership_version': 1,
          'hidden': false,
          'profile': 'deskbot',
          'steps': {
            'paired': true,
            'wifi': true,
            'conversation': false,
            'voice': false,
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
  setUp(() => FlutterSecureStorage.setMockInitialValues({}));

  test('DeskbotMedia.heroFor selects authentic local responsive & dark assets', () {
    expect(
      DeskbotMedia.heroFor(width: 390, dark: false),
      'assets/images/nemo/hero-small.webp',
    );
    expect(
      DeskbotMedia.heroFor(width: 1280, dark: false),
      'assets/images/nemo/hero.webp',
    );
    expect(
      DeskbotMedia.heroFor(width: 390, dark: true),
      'assets/images/nemo/night.webp',
    );
    expect(
      DeskbotMedia.heroFor(width: 1280, dark: true),
      'assets/images/nemo/night.webp',
    );
  });

  for (final entry in <(Size, bool, double, String)>[
    (const Size(360, 800), false, 1.0, 'assets/images/nemo/hero-small.webp'),
    (const Size(360, 800), true, 1.0, 'assets/images/nemo/night.webp'),
    (const Size(1280, 800), false, 1.0, 'assets/images/nemo/hero.webp'),
    (const Size(360, 800), false, 2.0, 'assets/images/nemo/hero-small.webp'),
  ]) {
    final (size, dark, scale, expectedHero) = entry;
    testWidgets(
        'Overview renders authentic hero and 3D CAD discovery cards at ${size.width.toInt()}x${size.height.toInt()} ${dark ? "dark" : "light"} textScale=$scale',
        (tester) async {
      tester.view.devicePixelRatio = 1.0;
      tester.view.physicalSize = size;
      addTearDown(() {
        tester.view.resetPhysicalSize();
        tester.view.resetDevicePixelRatio();
      });

      final api = _mockApi();
      final ws = _FakeWs();
      final dev = _FakeDevice(api, ws);

      await tester.pumpWidget(
        ProviderScope(
          overrides: [
            apiClientProvider.overrideWithValue(api),
            wsClientProvider.overrideWithValue(ws),
            authControllerProvider.overrideWith((_) => _FakeAuth(api)),
            deviceControllerProvider.overrideWith((_) => dev),
          ],
          child: MaterialApp(
            theme: dark ? NemoTheme.studioDark() : NemoTheme.studio(),
            builder: (context, child) => MediaQuery(
              data: MediaQuery.of(context)
                  .copyWith(textScaler: TextScaler.linear(scale)),
              child: child!,
            ),
            home: const Scaffold(body: DashboardScreen()),
          ),
        ),
      );
      await tester.pumpAndSettle();

      expect(tester.takeException(), isNull);
      final images = tester.widgetList<Image>(find.byType(Image));
      final paths = images
          .map((w) => w.image)
          .whereType<AssetImage>()
          .map((a) => a.assetName)
          .toSet();
      // v1.1.1 renders muted hero-loop.webp (with responsive/dark poster fallback inside frameBuilder).
      expect(
        paths.contains(DeskbotMedia.heroLoop) || paths.contains(expectedHero),
        isTrue,
      );
      expect(paths, contains(DeskbotMedia.cardWakeRender));
      expect(paths, contains(DeskbotMedia.cardTouchRender));
      expect(paths, contains(DeskbotMedia.cardRestRender));
      // Overview stays streamlined (no redundant utility shortcuts).
      expect(find.text('Thông báo & nhạc'), findsNothing);
      expect(find.text('Cập nhật firmware'), findsNothing);
    });
  }

  testWidgets('NemoDiscoveryArtwork gracefully keeps card tree when image exists',
      (tester) async {
    await tester.pumpWidget(
      MaterialApp(
        theme: NemoTheme.studio(),
        home: const Scaffold(
          body: SizedBox(
            width: 200,
            height: 120,
            child: NemoDiscoveryArtwork(kind: DiscoveryArtKind.interaction),
          ),
        ),
      ),
    );
    await tester.pumpAndSettle();
    expect(find.byType(Image), findsOneWidget);
    expect(tester.takeException(), isNull);
  });
}
