import 'package:dio/dio.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:flutter_secure_storage/flutter_secure_storage.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/models/nemo_models.dart';
import 'package:nemo_app/core/network/api_client.dart';
import 'package:nemo_app/core/providers/app_providers.dart';
import 'package:nemo_app/features/pairing/device_controller.dart';
import 'package:nemo_app/features/pairing/manage_devices_screen.dart';

class _Controller extends DeviceController {
  _Controller(Ref ref)
      : super(
            userId: 'owner',
            api: ref.read(apiClientProvider),
            ws: ref.read(wsClientProvider),
            storage: ref.read(tokenStorageProvider)) {
    state = const DeviceState(
      devices: [
        NemoDevice(deviceId: 'bot-a', name: 'Nemo'),
        NemoDevice(deviceId: 'bot-b', name: 'Nemo'),
        NemoDevice(deviceId: 'bot-c', name: 'Nemo'),
      ],
      activeDeviceId: 'bot-b',
    );
  }
}

void main() {
  testWidgets('Unlink requires confirmation and preserves the list on failure',
      (tester) async {
    FlutterSecureStorage.setMockInitialValues({});
    await tester.binding.setSurfaceSize(const Size(360, 760));
    addTearDown(() => tester.binding.setSurfaceSize(null));
    final api = NemoApiClient(
        readAccessToken: () async => 'fixture',
        refreshAccessToken: () async => null);
    addTearDown(() => api.raw.close());
    final requests = <String>[];
    api.raw.interceptors.add(InterceptorsWrapper(onRequest: (request, handler) {
      requests.add('${request.method} ${request.path}');
      if (requests.length == 1) {
        handler.reject(DioException(requestOptions: request));
      } else {
        handler.resolve(Response(requestOptions: request, data: {'ok': true}));
      }
    }));
    late _Controller controller;
    await tester.pumpWidget(ProviderScope(overrides: [
      apiClientProvider.overrideWithValue(api),
      deviceControllerProvider
          .overrideWith((ref) => controller = _Controller(ref)),
    ], child: const MaterialApp(home: ManageDevicesScreen())));

    Future<void> choose(String action) async {
      await tester.tap(find.descendant(
          of: find.widgetWithText(ListTile, 'bot-b'),
          matching: find.text('Hủy liên kết')));
      await tester.pumpAndSettle();
      expect(find.textContaining('(bot-b)'), findsOneWidget);
      await tester.tap(find.descendant(
          of: find.byType(AlertDialog), matching: find.text(action)));
      await tester.pumpAndSettle();
    }

    await choose('Giữ liên kết');
    expect(requests, isEmpty);
    await choose('Hủy liên kết');
    expect(find.text('Không thể hủy liên kết thiết bị'), findsOneWidget);
    expect(controller.selectedId, 'bot-b');
    expect(find.byType(ListTile), findsNWidgets(3));
    await choose('Hủy liên kết');
    expect(requests, List.filled(2, 'DELETE /api/v1/devices/bot-b'));
    expect(find.text('bot-b'), findsNothing);
    expect(find.text('bot-a'), findsOneWidget);
    expect(find.text('bot-c'), findsOneWidget);
    expect(controller.selectedId, isNull);
  });
}
