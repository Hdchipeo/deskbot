import 'dart:async';

import 'package:dio/dio.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/models/nemo_models.dart';
import 'package:nemo_app/core/network/api_client.dart';
import 'package:nemo_app/core/network/ws_client.dart';
import 'package:nemo_app/core/storage/token_storage.dart';
import 'package:nemo_app/core/theme/nemo_theme.dart';
import 'package:nemo_app/features/pairing/device_controller.dart';
import 'package:nemo_app/features/scheduler/schedule_controller.dart';
import 'package:nemo_app/features/scheduler/schedule_screen.dart';

class _FakeWs extends NemoWsClient {
  _FakeWs() : super(readAccessToken: () async => null);
  final _ctrl = StreamController<Map<String, dynamic>>.broadcast(sync: true);
  @override
  Stream<Map<String, dynamic>> get events => _ctrl.stream;
}

class _FakeDevice extends DeviceController {
  _FakeDevice(NemoApiClient api, NemoWsClient ws, {String deviceId = 'dev-1'})
      : super(userId: 'owner-1', api: api, ws: ws, storage: TokenStorage()) {
    state = DeviceState(
      devices: [
        NemoDevice(deviceId: deviceId, name: 'Nemo', online: true),
      ],
      activeDeviceId: deviceId,
      ready: true,
    );
  }

  final List<Map<String, dynamic>> calendarSyncPayloads = [];

  @override
  Future<Map<String, dynamic>> sendRpc(
    String cmd, {
    Map<String, dynamic> params = const {},
    Duration? timeout,
  }) async {
    if (cmd == 'calendar_sync') {
      calendarSyncPayloads.add(params);
      final items = (params['items'] as List?) ?? const [];
      if (items.length > ScheduleController.maxDeviceUpcomingEvents) {
        return {'ok': false, 'error': 'Calendar exceeds 32 upcoming items'};
      }
      return {'ok': true, 'data': {'count': items.length, 'persisted': true}};
    }
    return {'ok': true, 'data': {'persisted': true}};
  }
}

class _InMemorySchedulesBackend {
  final List<Map<String, dynamic>> items = [];
  int postCount = 0;
  int putCount = 0;
  final Set<String> failTitles = {};

  NemoApiClient createApi({String deviceId = 'dev-1'}) {
    final api = NemoApiClient(
      readAccessToken: () async => 'fixture-token',
      refreshAccessToken: () async => null,
    );
    api.raw.interceptors.add(InterceptorsWrapper(
      onRequest: (options, handler) {
        final path = options.path;
        if (options.method == 'GET' && path.endsWith('/schedules/bundle')) {
          handler.resolve(Response(
            requestOptions: options,
            statusCode: 200,
            data: {
              'ok': true,
              'device_id': deviceId,
              'version': items.length,
              'items': List<Map<String, dynamic>>.from(items),
            },
          ));
          return;
        }
        if (options.method == 'GET' && path.endsWith('/schedules')) {
          handler.resolve(Response(
            requestOptions: options,
            statusCode: 200,
            data: {
              'ok': true,
              'items': List<Map<String, dynamic>>.from(items),
            },
          ));
          return;
        }
        if (options.method == 'POST' && path.endsWith('/schedules')) {
          final body = Map<String, dynamic>.from(options.data as Map);
          final title = body['title'] as String? ?? '';
          if (failTitles.contains(title)) {
            handler.reject(DioException(
              requestOptions: options,
              response: Response(
                requestOptions: options,
                statusCode: 500,
                data: {'error': 'Temporary failure'},
              ),
            ));
            return;
          }
          postCount++;
          final row = {
            'id': 'row_$postCount',
            'device_id': deviceId,
            'kind': body['kind'],
            'title': title,
            'payload': Map<String, dynamic>.from(body['payload'] as Map),
            'enabled': true,
            'version': 1,
          };
          items.add(row);
          handler.resolve(Response(
            requestOptions: options,
            statusCode: 201,
            data: {'ok': true, 'item': row},
          ));
          return;
        }
        if (options.method == 'PUT' && path.contains('/schedules/')) {
          putCount++;
          final id = path.split('/').last;
          final body = Map<String, dynamic>.from(options.data as Map);
          final idx = items.indexWhere((e) => e['id'] == id);
          if (idx >= 0) {
            items[idx] = {
              ...items[idx],
              'title': body['title'] ?? items[idx]['title'],
              'payload': body['payload'] ?? items[idx]['payload'],
            };
          }
          handler.resolve(Response(
            requestOptions: options,
            statusCode: 200,
            data: {'ok': true, 'item': idx >= 0 ? items[idx] : {}},
          ));
          return;
        }
        handler.resolve(
            Response(requestOptions: options, statusCode: 200, data: {}));
      },
    ));
    return api;
  }
}

List<Map<String, dynamic>> _makeRows(
  int count, {
  String prefix = 'Sự kiện mẫu',
  bool allDay = false,
  bool recurring = false,
  String calendar = 'Cá nhân',
}) {
  final base = DateTime.now().add(const Duration(hours: 2));
  return List.generate(
    count,
    (i) => {
      'id': 'evt_$i',
      'title': '$prefix ${i + 1}',
      'start_ms': base.add(Duration(hours: i)).millisecondsSinceEpoch,
      'all_day': allDay,
      'recurring': recurring,
      'calendar': calendar,
      'source_kind': 'calendar',
    },
  );
}

void main() {
  group('P2 ScheduleController.importCalendarBatch', () {
    test('syncs >20 events (25) without artificial 20-item cap and deduplicates on rerun',
        () async {
      final backend = _InMemorySchedulesBackend();
      final api = backend.createApi();
      final ws = _FakeWs();
      final dev = _FakeDevice(api, ws);
      final ctrl = ScheduleController(api: api, deviceCtrl: dev);

      // Add a user-created alarm that must stay completely untouched.
      backend.items.add({
        'id': 'user_alarm_1',
        'device_id': 'dev-1',
        'kind': 'alarm',
        'title': 'Báo thức cá nhân',
        'payload': {'hour': 6, 'minute': 30},
        'enabled': true,
        'version': 1,
      });

      final rows = _makeRows(25);
      final res1 = await ctrl.importCalendarBatch(rows);

      expect(res1.imported, 25);
      expect(res1.alreadySynced, 0);
      expect(res1.skippedCapacity, 0);
      expect(res1.hasFailures, isFalse);
      expect(res1.deviceSynced, isTrue);
      expect(backend.items.any((e) => e['id'] == 'user_alarm_1'), isTrue);
      expect(
        (dev.calendarSyncPayloads.last['items'] as List).length,
        25,
      );

      // Rerun produces zero duplicate posts and counts all 25 as alreadySynced.
      final postsBefore = backend.postCount;
      final res2 = await ctrl.importCalendarBatch(rows);
      expect(res2.imported, 0);
      expect(res2.updated, 0);
      expect(res2.alreadySynced, 25);
      expect(backend.postCount, postsBefore);
    });

    test('caps upcoming timed events at ESP32 hardware limit 32 (nearest first)',
        () async {
      final backend = _InMemorySchedulesBackend();
      final api = backend.createApi();
      final ws = _FakeWs();
      final dev = _FakeDevice(api, ws);
      final ctrl = ScheduleController(api: api, deviceCtrl: dev);

      final rows = _makeRows(38);
      final res = await ctrl.importCalendarBatch(rows);

      expect(res.totalRequested, 38);
      expect(res.imported, 32);
      expect(res.skippedCapacity, 6);
      expect(res.deviceSynced, isTrue);

      final syncedToRobot =
          (dev.calendarSyncPayloads.last['items'] as List).cast<Map>();
      expect(syncedToRobot.length, 32);
      expect(syncedToRobot.first['title'], 'Sự kiện mẫu 1');
      expect(syncedToRobot.last['title'], 'Sự kiện mẫu 32');
    });

    test('handles partial failure and retry-failed-only cleanly', () async {
      final backend = _InMemorySchedulesBackend()
        ..failTitles.addAll(['Sự kiện mẫu 2', 'Sự kiện mẫu 4']);
      final api = backend.createApi();
      final ws = _FakeWs();
      final dev = _FakeDevice(api, ws);
      final ctrl = ScheduleController(api: api, deviceCtrl: dev);

      final rows = _makeRows(5);
      final res1 = await ctrl.importCalendarBatch(rows);
      expect(res1.imported, 3);
      expect(res1.failedRows.length, 2);

      // Recover backend and retry only failed rows.
      backend.failTitles.clear();
      final res2 = await ctrl.importCalendarBatch(res1.failedRows);
      expect(res2.imported, 2);
      expect(res2.failedRows, isEmpty);
      expect(res2.deviceSynced, isTrue);
    });

    test('stops immediately when cancelled mid-batch', () async {
      final backend = _InMemorySchedulesBackend();
      final api = backend.createApi();
      final ws = _FakeWs();
      final dev = _FakeDevice(api, ws);
      final ctrl = ScheduleController(api: api, deviceCtrl: dev);

      var seen = 0;
      final res = await ctrl.importCalendarBatch(
        _makeRows(10),
        batchSize: 2,
        isCancelled: () => seen >= 3,
        onProgress: (done, _) => seen = done,
      );

      expect(res.cancelled, isTrue);
      expect(res.imported, lessThan(10));
      expect(res.imported, greaterThanOrEqualTo(2));
    });
  });

  group('P2 CalendarSyncDialog', () {
    testWidgets(
        'defaults to one-tap Đồng bộ tất cả (N), toggles Chọn từng mục, and shows result breakdown',
        (tester) async {
      final rows = _makeRows(35);
      List<Map<String, dynamic>>? syncedInput;

      await tester.pumpWidget(
        ProviderScope(
          child: MaterialApp(
            theme: NemoTheme.studio(),
            home: Scaffold(
              body: CalendarSyncDialog(
                reminders: false,
                rows: rows,
                onSync: (input, {required isCancelled, required onProgress}) async {
                  syncedInput = input;
                  onProgress(32, 35);
                  return const CalendarImportResult(
                    totalRequested: 35,
                    imported: 32,
                    skippedCapacity: 3,
                    deviceSynced: true,
                  );
                },
              ),
            ),
          ),
        ),
      );
      await tester.pumpAndSettle();

      // Shows honest 32-item capacity note and one-tap primary button.
      expect(find.textContaining('32 sự kiện sắp tới'), findsOneWidget);
      expect(find.text('Đồng bộ tất cả (35)'), findsOneWidget);
      expect(find.text('Chọn từng mục'), findsOneWidget);

      // Toggle secondary manual selection mode and back.
      await tester.tap(find.byKey(const Key('calendar_toggle_select_mode')));
      await tester.pumpAndSettle();
      expect(find.text('Bỏ chọn'), findsOneWidget);
      expect(find.text('Đồng bộ (35)'), findsOneWidget);
      await tester.tap(find.byKey(const Key('calendar_toggle_select_mode')));
      await tester.pumpAndSettle();

      // One tap syncs all eligible rows and renders truthful breakdown.
      await tester.tap(find.byKey(const Key('calendar_sync_primary_btn')));
      await tester.pumpAndSettle();
      expect(syncedInput?.length, 35);
      expect(find.text('Đã thêm mới'), findsOneWidget);
      expect(find.text('32'), findsOneWidget);
      expect(find.text('3'), findsOneWidget);
      expect(find.textContaining('Đã đồng bộ lên Nemo Cloud và Deskbot.'),
          findsOneWidget);
    });
  });
}
