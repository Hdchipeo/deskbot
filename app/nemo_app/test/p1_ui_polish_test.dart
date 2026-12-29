import 'dart:async';

import 'package:dio/dio.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/models/nemo_models.dart';
import 'package:nemo_app/core/network/api_client.dart';
import 'package:nemo_app/core/network/ws_client.dart';
import 'package:nemo_app/core/providers/app_providers.dart';
import 'package:nemo_app/core/storage/token_storage.dart';
import 'package:nemo_app/core/theme/nemo_theme.dart';
import 'package:nemo_app/features/auth/auth_controller.dart';
import 'package:nemo_app/features/customize/customize_screen.dart';
import 'package:nemo_app/features/pairing/device_controller.dart';
import 'package:nemo_app/features/scheduler/schedule_controller.dart';
import 'package:nemo_app/features/scheduler/schedule_screen.dart';

const _device = NemoDevice(
  deviceId: 'deskbot-p1-fixture',
  name: 'Nemo',
  ownershipVersion: 1,
  quickStartEnabled: true,
  online: true,
);

class _Socket extends NemoWsClient {
  _Socket() : super(readAccessToken: () async => null);
  final _ctrl = StreamController<Map<String, dynamic>>.broadcast(sync: true);
  @override
  Stream<Map<String, dynamic>> get events => _ctrl.stream;
}

class _Auth extends AuthController {
  _Auth(NemoApiClient api) : super(api: api, storage: TokenStorage()) {
    state = const AuthState(
      status: AuthStatus.authenticated,
      user: NemoUser(
        id: 'owner-p1-fixture',
        email: 'owner@fixture.test',
        displayName: 'Fixture Owner',
      ),
    );
  }

  @override
  Future<void> restoreSession() async {}
}

class _Device extends DeviceController {
  _Device(
    NemoApiClient api,
    NemoWsClient ws, {
    bool ready = true,
    Map<String, dynamic> telemetry = const {
      'pack': 'nemo_cyber_future',
      'volume_pct': 75,
      'eye_theme': 'emo_classic',
    },
    this.rpcHandler,
  }) : super(
          userId: 'owner-p1-fixture',
          api: api,
          ws: ws,
          storage: TokenStorage(),
        ) {
    state = DeviceState(
      devices: const [_device],
      activeDeviceId: _device.deviceId,
      ready: ready,
      telemetry: telemetry,
    );
  }

  final List<Map<String, dynamic>> sentRpcs = [];
  final Future<Map<String, dynamic>> Function(
      String cmd, Map<String, dynamic> params)? rpcHandler;

  @override
  Future<Map<String, dynamic>> sendRpc(
    String cmd, {
    Map<String, dynamic> params = const {},
    Duration? timeout,
  }) async {
    sentRpcs.add({'cmd': cmd, 'params': params});
    if (rpcHandler != null) return rpcHandler!(cmd, params);
    return {'ok': true, 'data': params};
  }

  @override
  Future<void> refreshStatus() async {}
}

class _Schedule extends ScheduleController {
  _Schedule(
    NemoApiClient api,
    DeviceController deviceCtrl, {
    List<ScheduleItem> items = const [],
  }) : super(api: api, deviceCtrl: deviceCtrl) {
    state = ScheduleState(
      loaded: true,
      soundLoaded: true,
      items: items,
    );
  }

  AlarmSoundConfig? lastSavedConfig;
  String? lastPreviewSound;
  int? lastPreviewVol;

  @override
  Future<void> ensureLoaded() async {}
  @override
  Future<void> load() async {}
  @override
  Future<void> ensureSoundsLoaded() async {}
  @override
  Future<void> loadSounds() async {}

  @override
  Future<bool> saveSoundConfig(AlarmSoundConfig next) async {
    lastSavedConfig = next;
    state = state.copyWith(soundConfig: next);
    return true;
  }

  @override
  Future<void> previewSound(String sound, int volumePct) async {
    lastPreviewSound = sound;
    lastPreviewVol = volumePct;
  }
}

NemoApiClient _mockApi() {
  final api = NemoApiClient(
    readAccessToken: () async => 'fixture-token',
    refreshAccessToken: () async => null,
  );
  api.raw.interceptors.add(InterceptorsWrapper(onRequest: (options, handler) {
    handler.resolve(Response(requestOptions: options, statusCode: 200, data: {}));
  }));
  return api;
}

Widget _wrap({
  required Widget child,
  required NemoApiClient api,
  required _Socket ws,
  required _Device dev,
  _Schedule? sch,
  bool dark = false,
  double textScale = 1.0,
}) {
  return ProviderScope(
    overrides: [
      apiClientProvider.overrideWithValue(api),
      wsClientProvider.overrideWithValue(ws),
      authControllerProvider.overrideWith((_) => _Auth(api)),
      deviceControllerProvider.overrideWith((_) => dev),
      if (sch != null) scheduleControllerProvider.overrideWith((_) => sch),
    ],
    child: MaterialApp(
      theme: dark ? NemoTheme.studioDark() : NemoTheme.studio(),
      builder: (context, inner) => MediaQuery(
        data: MediaQuery.of(context).copyWith(
          textScaler: TextScaler.linear(textScale),
        ),
        child: inner!,
      ),
      home: child,
    ),
  );
}

List<ScheduleItem> _fixtureSchedules() => List.generate(
      10,
      (i) => ScheduleItem(
        id: 'fixture-sch-$i',
        deviceId: _device.deviceId,
        kind: i.isEven ? ScheduleKind.alarm : ScheduleKind.reminder,
        title: 'Lịch mẫu số ${i + 1}',
        payload: {'hour': 7 + i, 'minute': (i * 5) % 60},
      ),
    );

void main() {
  group('P1-A CustomizeScreen', () {
    testWidgets(
        'hides consumer SFX OTA button, shows concise Nemo Tương Lai label, and preserves nemo_cyber_future key',
        (tester) async {
      final api = _mockApi();
      final ws = _Socket();
      final dev = _Device(
        api,
        ws,
        rpcHandler: (cmd, params) async {
          if (cmd == 'set_sound_pack') {
            return {'ok': true, 'data': {'pack': params['pack']}};
          }
          return {'ok': true, 'data': {}};
        },
      );

      await tester.pumpWidget(_wrap(
        api: api,
        ws: ws,
        dev: dev,
        child: const Scaffold(body: CustomizeScreen()),
      ));
      await tester.pumpAndSettle();
      await tester.scrollUntilVisible(
        find.text('Âm thanh & Chuyển động'),
        300,
        scrollable: find.byType(Scrollable).first,
      );
      await tester.pumpAndSettle();

      // Consumer OTA trigger must not exist anywhere on the screen.
      expect(find.text('Đồng bộ gói SFX Tương lai (OTA)'), findsNothing);
      expect(find.textContaining('Đồng bộ gói SFX'), findsNothing);
      expect(find.textContaining('(OTA)'), findsNothing);
      expect(find.text('Nemo Tương Lai'), findsOneWidget);
      expect(find.text('Nemo Tương lai (Sci-Fi / Minion)'), findsNothing);

      // Selecting another preset sends set_sound_pack with exact backend key.
      await tester.tap(find.text('Nemo Tương Lai'));
      await tester.pumpAndSettle();
      await tester.tap(find.text('Robot Sci-Fi').last);
      await tester.pumpAndSettle();

      final packCalls =
          dev.sentRpcs.where((e) => e['cmd'] == 'set_sound_pack').toList();
      expect(packCalls.length, 1);
      expect(packCalls.single['params'], {'pack': 'droid_sci_fi'});
      expect(find.text('Đã đổi hiệu ứng: Robot Sci-Fi'), findsOneWidget);
    });

    testWidgets(
        'surfaces truthful Vietnamese error when sound pack is missing/unsupported',
        (tester) async {
      final api = _mockApi();
      final ws = _Socket();
      final dev = _Device(
        api,
        ws,
        telemetry: const {'pack': 'deskbot_core', 'volume_pct': 70},
        rpcHandler: (cmd, params) async {
          if (cmd == 'set_sound_pack') {
            return {'ok': false, 'error': 'Pack not found on SD'};
          }
          return {'ok': true, 'data': {}};
        },
      );

      await tester.pumpWidget(_wrap(
        api: api,
        ws: ws,
        dev: dev,
        child: const Scaffold(body: CustomizeScreen()),
      ));
      await tester.pumpAndSettle();
      await tester.scrollUntilVisible(
        find.text('Mặc định'),
        300,
        scrollable: find.byType(Scrollable).first,
      );
      await tester.pumpAndSettle();

      await tester.tap(find.text('Mặc định'));
      await tester.pumpAndSettle();
      await tester.tap(find.text('Nemo Tương Lai').last);
      await tester.pumpAndSettle();

      expect(
          find.text('Gói âm thanh chưa sẵn sàng trên Nemo'), findsOneWidget);
      expect(find.textContaining('Đã đổi hiệu ứng'), findsNothing);
    });

    for (final entry in <(Size, bool, double)>[
      (const Size(320, 640), false, 1.0),
      (const Size(360, 800), false, 1.0),
      (const Size(360, 800), true, 1.0),
      (const Size(390, 844), false, 1.0),
      (const Size(430, 932), true, 1.0),
      (const Size(1280, 800), false, 1.0),
      (const Size(360, 800), false, 2.0),
    ]) {
      final (size, dark, scale) = entry;
      testWidgets(
          'CustomizeScreen has zero overflow at ${size.width.toInt()}x${size.height.toInt()} ${dark ? "dark" : "light"} textScale=$scale',
          (tester) async {
        tester.view.devicePixelRatio = 1.0;
        tester.view.physicalSize = size;
        addTearDown(() {
          tester.view.resetPhysicalSize();
          tester.view.resetDevicePixelRatio();
        });

        final api = _mockApi();
        final ws = _Socket();
        final dev = _Device(api, ws);

        await tester.pumpWidget(_wrap(
          api: api,
          ws: ws,
          dev: dev,
          dark: dark,
          textScale: scale,
          child: const Scaffold(body: CustomizeScreen()),
        ));
        await tester.pumpAndSettle();
        await tester.scrollUntilVisible(
          find.text('Nhảy theo nhạc'),
          300,
          scrollable: find.byType(Scrollable).first,
        );
        await tester.pumpAndSettle();

        expect(tester.takeException(), isNull);
      });
    }
  });

  group('P1-B ScheduleScreen', () {
    testWidgets(
        'hides ringtone OTA button, removes FAB, places inline Thêm lịch in header, shortens CTA to Bắt đầu, and prevents overlap at all scroll positions',
        (tester) async {
      tester.view.devicePixelRatio = 1.0;
      tester.view.physicalSize = const Size(360, 800);
      addTearDown(() {
        tester.view.resetPhysicalSize();
        tester.view.resetDevicePixelRatio();
      });

      final api = _mockApi();
      final ws = _Socket();
      final dev = _Device(api, ws);
      final items = _fixtureSchedules();
      final sch = _Schedule(api, dev, items: items);

      await tester.pumpWidget(_wrap(
        api: api,
        ws: ws,
        dev: dev,
        sch: sch,
        child: const ScheduleScreen(),
      ));
      await tester.pumpAndSettle();

      // Quick timer CTA shortened to single-line "Bắt đầu".
      expect(find.text('Bắt đầu'), findsOneWidget);
      expect(find.text('Bắt đầu hẹn giờ'), findsNothing);
      final startWidget = tester.widget<Text>(find.text('Bắt đầu'));
      expect(startWidget.maxLines, 1);

      // FloatingActionButton must be completely removed.
      expect(find.byType(FloatingActionButton), findsNothing);
      final addBtn = find.byKey(const Key('schedule_inline_add_button'));
      expect(addBtn, findsOneWidget);

      await tester.tap(find.text('Nhạc chuông & Âm lượng'));
      await tester.pumpAndSettle();

      expect(find.text('Đồng bộ nhạc chuông mới (OTA)'), findsNothing);
      expect(find.textContaining('Đồng bộ nhạc chuông'), findsNothing);
      expect(find.textContaining('(OTA)'), findsNothing);
      expect(find.text('Chuông báo thức'), findsOneWidget);
      expect(find.text('Chuông thông báo & nhắc nhở'), findsOneWidget);

      // Verify Play preview button meets 48x48 target and fires callback.
      final playButtons = find.byTooltip('Nghe thử');
      expect(playButtons, findsNWidgets(2));
      final playSize = tester.getSize(playButtons.first);
      expect(playSize.width, greaterThanOrEqualTo(48));
      expect(playSize.height, greaterThanOrEqualTo(48));
      await tester.tap(playButtons.first);
      await tester.pumpAndSettle();
      expect(sch.lastPreviewSound, 'alarms/apple_reflection_glow.ogg');
      expect(sch.lastPreviewVol, 85);

      // Verify alarm dropdown callback fires cleanly.
      await tester.tap(find.text('Apple · Reflection Glow'));
      await tester.pumpAndSettle();
      await tester.tap(find.text('Apple · Radial Chimes').last);
      await tester.pumpAndSettle();
      expect(sch.lastSavedConfig?.alarmSound, 'alarms/apple_radial_chimes.ogg');

      // Check top, intermediate (40%), and bottom scroll positions: inline Add
      // button must never overlap any visible Switch or delete IconButton.
      final scrollable = tester.state<ScrollableState>(
        find.byType(Scrollable).first,
      );
      for (final factor in [0.0, 0.4, 1.0]) {
        scrollable.position.jumpTo(scrollable.position.maxScrollExtent * factor);
        await tester.pumpAndSettle();
        if (addBtn.evaluate().isNotEmpty) {
          final addRect = tester.getRect(addBtn);
          for (final sw in find.byType(Switch).evaluate()) {
            expect(addRect.overlaps(tester.getRect(find.byElementPredicate((e) => e == sw))),
                isFalse,
                reason: 'Inline Thêm lịch overlaps a Switch at scroll=$factor');
          }
          for (final del in find.byTooltip('Xóa lịch').evaluate()) {
            expect(addRect.overlaps(tester.getRect(find.byElementPredicate((e) => e == del))),
                isFalse,
                reason: 'Inline Thêm lịch overlaps a delete button at scroll=$factor');
          }
        }
      }

      // Scroll back to header and confirm tapping inline "Thêm lịch" opens dialog.
      scrollable.position.jumpTo(0);
      await tester.pumpAndSettle();
      await tester.scrollUntilVisible(
        addBtn,
        150,
        scrollable: find.byType(Scrollable).first,
      );
      await tester.pumpAndSettle();
      await tester.tap(addBtn);
      await tester.pumpAndSettle();
      expect(find.text('Thêm lịch mới'), findsOneWidget);
      await tester.tap(find.text('Hủy'));
      await tester.pumpAndSettle();
    });

    for (final entry in <(Size, bool, double)>[
      (const Size(320, 640), false, 1.0),
      (const Size(360, 800), false, 1.0),
      (const Size(360, 800), true, 1.0),
      (const Size(390, 844), false, 1.0),
      (const Size(430, 932), true, 1.0),
      (const Size(1280, 800), false, 1.0),
      (const Size(360, 800), false, 2.0),
    ]) {
      final (size, dark, scale) = entry;
      testWidgets(
          'ScheduleScreen has zero overflow at ${size.width.toInt()}x${size.height.toInt()} ${dark ? "dark" : "light"} textScale=$scale',
          (tester) async {
        tester.view.devicePixelRatio = 1.0;
        tester.view.physicalSize = size;
        addTearDown(() {
          tester.view.resetPhysicalSize();
          tester.view.resetDevicePixelRatio();
        });

        final api = _mockApi();
        final ws = _Socket();
        final dev = _Device(api, ws);
        final sch = _Schedule(api, dev, items: _fixtureSchedules());

        await tester.pumpWidget(_wrap(
          api: api,
          ws: ws,
          dev: dev,
          sch: sch,
          dark: dark,
          textScale: scale,
          child: const ScheduleScreen(),
        ));
        await tester.pumpAndSettle();

        await tester.scrollUntilVisible(
          find.text('Nhạc chuông & Âm lượng'),
          200,
          scrollable: find.byType(Scrollable).first,
        );
        await tester.pumpAndSettle();
        await tester.tap(find.text('Nhạc chuông & Âm lượng'));
        await tester.pumpAndSettle();

        expect(tester.takeException(), isNull);
      });
    }
  });
}
