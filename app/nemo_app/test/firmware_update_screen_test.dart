import 'package:dio/dio.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/network/api_client.dart';
import 'package:nemo_app/core/providers/app_providers.dart';
import 'package:nemo_app/features/ota/firmware_update_screen.dart';

void main() {
  testWidgets('OTA approval is device scoped and success requires valid state',
      (tester) async {
    final api = NemoApiClient(
        readAccessToken: () async => null,
        refreshAccessToken: () async => null);
    Map<String, dynamic>? job;
    final release = {
      'release_id': 'nemo-6',
      'version': '2.6.0-nemo.6',
      'size': 4296000,
      'notes': 'Pilot'
    };
    final requests = <RequestOptions>[];
    api.raw.interceptors.add(InterceptorsWrapper(onRequest: (request, handler) {
      requests.add(request);
      if (request.method == 'POST') {
        job = {'state': 'approved', 'version': '2.6.0-nemo.6', 'progress': 0};
      }
      handler.resolve(Response(requestOptions: request, statusCode: 200, data: {
        'ok': true,
        'current': {'version': '2.6.0-nemo.5'},
        'release': release,
        'job': job,
      }));
    }));
    await tester.pumpWidget(ProviderScope(
      overrides: [apiClientProvider.overrideWithValue(api)],
      child:
          const MaterialApp(home: FirmwareUpdateScreen(deviceId: 'deskbot-02')),
    ));
    await tester.pumpAndSettle();
    expect(find.text('2.6.0-nemo.5'), findsOneWidget);
    await tester.tap(find.text('Cập nhật ngay'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Xác nhận'));
    await tester.pump();
    await tester.pump(const Duration(milliseconds: 500));
    final post = requests.singleWhere((r) => r.method == 'POST');
    expect(post.path, '/api/v1/devices/deskbot-02/ota');
    expect(post.data, {'release_id': 'nemo-6'});
    expect(find.text('Đang chờ thiết bị sẵn sàng'), findsOneWidget);
    expect(find.text('Cập nhật thành công'), findsNothing);
    job = {'state': 'valid', 'version': '2.6.0-nemo.6', 'progress': 100};
    await tester.pump(const Duration(seconds: 5));
    await tester.pump();
    expect(find.text('Cập nhật thành công'), findsOneWidget);
    await tester.pumpWidget(const SizedBox());
    api.raw.close();
  });
}
