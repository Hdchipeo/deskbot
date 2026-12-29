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
  Future<Map<String, dynamic>> Function(Map<String, dynamic> params)?
      calendarSyncOverride;

  @override
  Future<Map<String, dynamic>> sendRpc(
    String cmd, {
    Map<String, dynamic> params = const {},
    Duration? timeout,
  }) async {
    if (cmd == 'calendar_sync') {
      calendarSyncPayloads.add(params);
      if (calendarSyncOverride != null) return calendarSyncOverride!(params);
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
              'enabled': body['enabled'] ?? items[idx]['enabled'],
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
  int startIndex = 0,
  String prefix = 'Sự kiện mẫu',
  bool allDay = false,
  bool recurring = false,
  String calendar = 'Cá nhân',
}) {
  final base = DateTime.now().add(const Duration(hours: 2));
  return List.generate(
    count,
    (offset) {
      final i = startIndex + offset;
      return {
        'id': 'evt_$i',
        'title': '$prefix ${i + 1}',
        'start_ms': base.add(Duration(hours: i)).millisecondsSinceEpoch,
        'all_day': allDay,
        'recurring': recurring,
        'calendar': calendar,
        'source_kind': 'calendar',
      };
    },
  );
}

void main() {
  group('P2 ScheduleController safety & capacity', () {
    test('synthetic progression 19 -> 21 -> 32 -> 33 preserves prior 32 and defers 33rd',
        () async {
      final backend = _InMemorySchedulesBackend();
      final api = backend.createApi();
      final ws = _FakeWs();
      final dev = _FakeDevice(api, ws);
      final ctrl = ScheduleController(api: api, deviceCtrl: dev);
      final all33 = _makeRows(33);

      // Step 1: 19 items
      final r19 = await ctrl.importCalendarBatch(all33.take(19).toList());
      expect(r19.imported, 19);
      expect(r19.deviceSynced, isTrue);
      expect(r19.deviceAppliedCount, 19);
      expect(dev.calendarSyncPayloads.length, 1);

      // Step 2: 21 items (19 unchanged + 2 new)
      final r21 = await ctrl.importCalendarBatch(all33.take(21).toList());
      expect(r21.alreadySynced, 19);
      expect(r21.imported, 2);
      expect(r21.deviceAppliedCount, 21);
      expect(dev.calendarSyncPayloads.length, 2);

      // Step 3: 32 items (21 unchanged + 11 new)
      final r32 = await ctrl.importCalendarBatch(all33.take(32).toList());
      expect(r32.alreadySynced, 21);
      expect(r32.imported, 11);
      expect(r32.deviceAppliedCount, 32);
      expect(r32.deferredOverflowCount, 0);
      expect(dev.calendarSyncPayloads.length, 3);

      // Step 4: add a 33rd item -> explicitly deferred, all 32 prior preserved!
      final r33 = await ctrl.importCalendarBatch(all33);
      expect(r33.existingPreservedCount, 32);
      expect(r33.alreadySynced, 32);
      expect(r33.imported, 0);
      expect(r33.deferredOverflowCount, 1);
      expect(r33.deviceSynced, isTrue);
      expect(r33.deviceAppliedCount, 32);
      expect(backend.items.length, 32);
      expect(
        (dev.calendarSyncPayloads.last['items'] as List).length,
        32,
      );
    });

    test('preserves 5 existing enabled events, imports 27 of 30 incoming, and sends ONE calendar_sync RPC',
        () async {
      final backend = _InMemorySchedulesBackend();
      final base = DateTime.now().add(const Duration(hours: 1));
      for (var i = 0; i < 5; i++) {
        backend.items.add({
          'id': 'existing_$i',
          'device_id': 'dev-1',
          'kind': 'event',
          'title': 'Lịch cũ $i',
          'payload': {
            'calendar_key': 'calendar:existing_$i',
            'source_kind': 'calendar',
            'start_ms': base.add(Duration(minutes: i * 10)).millisecondsSinceEpoch,
            'all_day': false,
          },
          'enabled': true,
          'version': 1,
        });
      }
      // Also add 1 disabled/cancelled event which must NOT occupy a slot.
      backend.items.add({
        'id': 'cancelled_1',
        'device_id': 'dev-1',
        'kind': 'event',
        'title': 'Lịch đã hủy',
        'payload': {
          'calendar_key': 'calendar:cancelled_1',
          'source_kind': 'calendar',
          'start_ms': base.add(const Duration(hours: 20)).millisecondsSinceEpoch,
          'all_day': false,
        },
        'enabled': false,
        'version': 1,
      });

      final api = backend.createApi();
      final ws = _FakeWs();
      final dev = _FakeDevice(api, ws);
      final ctrl = ScheduleController(api: api, deviceCtrl: dev);

      final incoming = _makeRows(30, startIndex: 100);
      final pf = await ctrl.preflightCalendarImport(incoming);
      expect(pf.existingEnabledTimedCount, 5);
      expect(pf.availableNewTimedSlots, 27);
      expect(pf.toApplyNow.length, 27);
      expect(pf.deferredOverflow.length, 3);

      final res = await ctrl.importCalendarBatch(incoming, batchSize: 10);
      expect(res.imported, 27);
      expect(res.deferredOverflowCount, 3);
      expect(res.existingPreservedCount, 5);
      expect(res.deviceSynced, isTrue);
      expect(res.deviceAppliedCount, 32);
      // MUST send exactly ONE replacement RPC (never batched per chunk!).
      expect(dev.calendarSyncPayloads.length, 1);
    });

    test('handles moved recurring occurrence as new key and non-recurring move as update',
        () async {
      final backend = _InMemorySchedulesBackend();
      final api = backend.createApi();
      final ws = _FakeWs();
      final dev = _FakeDevice(api, ws);
      final ctrl = ScheduleController(api: api, deviceCtrl: dev);

      final t1 = DateTime.now().add(const Duration(hours: 4)).millisecondsSinceEpoch;
      final t2 = DateTime.now().add(const Duration(hours: 6)).millisecondsSinceEpoch;

      final r1 = await ctrl.importCalendarBatch([
        {
          'id': 'rec_1',
          'title': 'Họp định kỳ',
          'start_ms': t1,
          'recurring': true,
          'all_day': false,
          'source_kind': 'calendar',
        },
        {
          'id': 'single_1',
          'title': 'Hẹn nha sĩ',
          'start_ms': t1,
          'recurring': false,
          'all_day': false,
          'source_kind': 'calendar',
        },
      ]);
      expect(r1.imported, 2);

      // Move both to t2: recurring creates distinct occurrence key; single updates in place.
      final r2 = await ctrl.importCalendarBatch([
        {
          'id': 'rec_1',
          'title': 'Họp định kỳ',
          'start_ms': t2,
          'recurring': true,
          'all_day': false,
          'source_kind': 'calendar',
        },
        {
          'id': 'single_1',
          'title': 'Hẹn nha sĩ (đổi giờ)',
          'start_ms': t2,
          'recurring': false,
          'all_day': false,
          'source_kind': 'calendar',
        },
      ]);
      expect(r2.imported, 1);
      expect(r2.updated, 1);
      expect(r2.deviceAppliedCount, 3);
    });

    test('partial Cloud write failure supports retry-failed-only', () async {
      final backend = _InMemorySchedulesBackend()
        ..failTitles.addAll(['Sự kiện mẫu 2', 'Sự kiện mẫu 4']);
      final api = backend.createApi();
      final ws = _FakeWs();
      final dev = _FakeDevice(api, ws);
      final ctrl = ScheduleController(api: api, deviceCtrl: dev);

      final res1 = await ctrl.importCalendarBatch(_makeRows(5));
      expect(res1.imported, 3);
      expect(res1.failedRows.length, 2);
      expect(res1.deviceAppliedCount, 3);

      backend.failTitles.clear();
      final res2 = await ctrl.importCalendarBatch(res1.failedRows);
      expect(res2.imported, 2);
      expect(res2.failedRows, isEmpty);
      expect(res2.deviceAppliedCount, 5);
    });

    test('older firmware without calendar_sync reports Cloud saved vs Nemo unsupported',
        () async {
      final backend = _InMemorySchedulesBackend();
      final api = backend.createApi();
      final ws = _FakeWs();
      final dev = _FakeDevice(api, ws)
        ..calendarSyncOverride = (_) async => {
              'ok': false,
              'error': 'Unknown command: calendar_sync',
            };
      final ctrl = ScheduleController(api: api, deviceCtrl: dev);

      final res = await ctrl.importCalendarBatch(_makeRows(3));
      expect(res.cloudSaved, 3);
      expect(res.deviceSynced, isFalse);
      expect(res.olderFirmware, isTrue);
      expect(res.deviceError, contains('Firmware hiện tại chưa hỗ trợ'));
    });

    test('ACK count mismatch fails closed instead of claiming Nemo applied',
        () async {
      final backend = _InMemorySchedulesBackend();
      final api = backend.createApi();
      final ws = _FakeWs();
      final dev = _FakeDevice(api, ws)
        ..calendarSyncOverride = (_) async => {
              'ok': true,
              'data': {'persisted': true, 'count': 2},
            };
      final ctrl = ScheduleController(api: api, deviceCtrl: dev);

      final res = await ctrl.importCalendarBatch(_makeRows(5));
      expect(res.cloudSaved, 5);
      expect(res.deviceSynced, isFalse);
      expect(res.deviceAppliedCount, 0);
      expect(res.deviceError, contains('không khớp (2/5)'));
    });

    test('direct syncDatedCalendar fails closed when >32 enabled events exist in Cloud',
        () async {
      final backend = _InMemorySchedulesBackend();
      final base = DateTime.now().add(const Duration(hours: 2));
      for (var i = 0; i < 34; i++) {
        backend.items.add({
          'id': 'over_$i',
          'device_id': 'dev-1',
          'kind': 'event',
          'title': 'Vượt $i',
          'payload': {
            'calendar_key': 'calendar:over_$i',
            'source_kind': 'calendar',
            'start_ms': base.add(Duration(hours: i)).millisecondsSinceEpoch,
            'all_day': false,
          },
          'enabled': true,
          'version': 1,
        });
      }
      final api = backend.createApi();
      final ws = _FakeWs();
      final dev = _FakeDevice(api, ws);
      final ctrl = ScheduleController(api: api, deviceCtrl: dev);

      final ok = await ctrl.syncDatedCalendar();
      expect(ok, isFalse);
      // Must NOT call robot replacement RPC to silently drop prior items.
      expect(dev.calendarSyncPayloads, isEmpty);
    });
  });

  group('P2 CalendarSyncDialog', () {
    testWidgets(
        'shows Đồng bộ 32/35 mục CTA and separates Cloud saved vs Nemo applied',
        (tester) async {
      final rows = _makeRows(35);
      final pf = CalendarSyncPreflight(
        existingEnabledTimedCount: 0,
        availableNewTimedSlots: 32,
        toApplyNow: rows.take(32).toList(),
        deferredOverflow: rows.skip(32).toList(),
      );

      await tester.pumpWidget(
        ProviderScope(
          child: MaterialApp(
            theme: NemoTheme.studio(),
            home: Scaffold(
              body: CalendarSyncDialog(
                reminders: false,
                rows: rows,
                preflight: pf,
                onSync: (input, {required isCancelled, required onProgress}) async {
                  return const CalendarImportResult(
                    totalRequested: 35,
                    imported: 32,
                    skippedCapacity: 3,
                    deviceSynced: true,
                    deviceAppliedCount: 32,
                  );
                },
              ),
            ),
          ),
        ),
      );
      await tester.pumpAndSettle();

      expect(find.text('Đồng bộ 32/35 mục'), findsOneWidget);
      expect(find.textContaining('tạm hoãn 3 mục'), findsOneWidget);

      await tester.tap(find.byKey(const Key('calendar_sync_primary_btn')));
      await tester.pumpAndSettle();

      expect(find.text('Trên Cloud'), findsOneWidget);
      expect(find.text('Trên robot Nemo'), findsOneWidget);
      expect(find.text('Đã áp dụng trên Nemo'), findsOneWidget);
      expect(find.text('32/32'), findsOneWidget);
      expect(find.text('3'), findsOneWidget);
    });
  });
}
