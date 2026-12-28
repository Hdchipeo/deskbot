import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:flutter_secure_storage/flutter_secure_storage.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/providers/app_providers.dart';
import 'package:nemo_app/core/models/nemo_models.dart';
import 'package:nemo_app/features/pairing/device_controller.dart';
import 'package:nemo_app/features/shell/nemo_shell_screen.dart';

class Fixture extends DeviceController {
  int calls = 0;
  int stops = 0;
  final played = <String>[];
  Fixture(Ref ref)
      : super(
            userId: 'test',
            api: ref.read(apiClientProvider),
            ws: ref.read(wsClientProvider),
            storage: ref.read(tokenStorageProvider)) {
    state = const DeviceState(
        devices: [
          NemoDevice(deviceId: 'deskbot-01', name: 'Nemo', online: true),
          NemoDevice(deviceId: 'deskbot-02', name: 'Nemo 2', online: true)
        ],
        activeDeviceId: 'deskbot-01',
        ready: true,
        telemetry: {'sd_mounted': true});
  }
  void switchBoard() {
    state = state.copyWith(activeDeviceId: 'deskbot-02');
  }

  @override
  Future<Map<String, dynamic>> sendRpc(String cmd,
      {Map<String, dynamic> params = const {}, Duration? timeout}) async {
    if (cmd == 'list_scenarios') calls++;
    if (cmd == 'play_scenario') played.add(params['name'] as String);
    if (cmd == 'stop_scenario') stops++;
    return {
      'ok': true,
      'data': {
        'items': ['A', 'B']
      }
    };
  }
}

void main() {
  testWidgets('Small screen, no ID collision, scenarios load once per board',
      (tester) async {
    FlutterSecureStorage.setMockInitialValues({});
    await tester.binding.setSurfaceSize(const Size(360, 760));
    addTearDown(() => tester.binding.setSurfaceSize(null));
    late Fixture device;
    await tester.pumpWidget(ProviderScope(overrides: [
      deviceControllerProvider.overrideWith((ref) => device = Fixture(ref))
    ], child: const MaterialApp(home: NemoShellScreen())));
    await tester.pump();
    expect(find.text('deskbot-01'), findsNothing);
    for (final name in ['Kịch bản', 'Tổng quan', 'Kịch bản']) {
      await tester.tap(find.text(name));
      await tester.pump();
      await tester.pump();
    }
    expect(device.calls, 1);
    device.switchBoard();
    await tester.pump();
    await tester.pump();
    expect(device.calls, 2);
  });

  testWidgets(
      'Dashboard random action cycles to a different confirmed scenario',
      (tester) async {
    FlutterSecureStorage.setMockInitialValues({});
    await tester.binding.setSurfaceSize(const Size(390, 844));
    addTearDown(() => tester.binding.setSurfaceSize(null));
    late Fixture device;
    await tester.pumpWidget(ProviderScope(overrides: [
      deviceControllerProvider.overrideWith((ref) => device = Fixture(ref))
    ], child: const MaterialApp(home: NemoShellScreen())));
    await tester.pump();
    final action = find.text('Kịch bản ngẫu nhiên');
    expect(tester.getTopLeft(action).dy,
        lessThan(tester.getTopLeft(find.text('Khám phá Nemo')).dy));
    await tester.ensureVisible(action);
    await tester.tap(action);
    await tester.pump();
    await tester.pump();
    await tester.tap(action);
    await tester.pump();
    await tester.pump();
    expect(device.played.length, 2);
    expect(device.played[0], isNot(device.played[1]));
    expect(device.calls, 1);
    await tester.tap(find.byTooltip('Dừng kịch bản'));
    await tester.pumpAndSettle();
    expect(device.stops, 1);
  });
}
