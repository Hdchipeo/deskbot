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
  testWidgets(
      'Completed release is never offered again when an older build is reported',
      (tester) async {
    final api = NemoApiClient(
        readAccessToken: () async => null,
        refreshAccessToken: () async => null);
    api.raw.interceptors.add(InterceptorsWrapper(onRequest: (request, handler) {
      handler.resolve(Response(requestOptions: request, statusCode: 200, data: {
        'ok': true,
        'current': {'version': '2.6.0-nemo.1', 'build_number': 1},
        'last_confirmed': {'version': '2.6.0-nemo.9', 'build_number': 9},
        'version_mismatch': true,
        'release': {
          'release_id': 'nemo-9',
          'version': '2.6.0-nemo.9',
          'build_number': 9
        },
        'job': {
          'release_id': 'nemo-9',
          'state': 'valid',
          'version': '2.6.0-nemo.9',
          'progress': 100
        },
      }));
    }));
    await tester.pumpWidget(ProviderScope(
        overrides: [apiClientProvider.overrideWithValue(api)],
        child: const MaterialApp(
            home: FirmwareUpdateScreen(deviceId: 'deskbot-01'))));
    await tester.pumpAndSettle();
    expect(find.text('Cập nhật ngay'), findsNothing);
    expect(find.text('Phiên bản cần đối chiếu'), findsOneWidget);
    expect(find.text('Cập nhật thành công'), findsOneWidget);
    await tester.pumpWidget(const SizedBox());
    api.raw.close();
  });

  testWidgets('An OTA confirmation expires when polling changes the release',
      (tester) async {
    final api = NemoApiClient(
        readAccessToken: () async => null,
        refreshAccessToken: () async => null);
    addTearDown(() => api.raw.close());
    var build = 6;
    var approvals = 0;
    api.raw.interceptors.add(InterceptorsWrapper(onRequest: (request, handler) {
      if (request.method == 'POST') approvals++;
      handler.resolve(Response(requestOptions: request, data: {
        'ok': true,
        'current': {'version': '2.6.0-nemo.5'},
        'release': {
          'release_id': 'nemo-$build',
          'version': '2.6.0-nemo.$build'
        },
      }));
    }));
    await tester.pumpWidget(ProviderScope(
        overrides: [apiClientProvider.overrideWithValue(api)],
        child:
            const MaterialApp(home: FirmwareUpdateScreen(deviceId: 'bot-a'))));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Cập nhật ngay'));
    await tester.pumpAndSettle();
    build = 7;
    await tester.pump(const Duration(seconds: 5));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Xác nhận'));
    await tester.pumpAndSettle();
    expect(approvals, 0);
    expect(find.text('Bản cập nhật 2.6.0-nemo.7'), findsOneWidget);
    await tester.pumpWidget(const SizedBox());
  });
}
