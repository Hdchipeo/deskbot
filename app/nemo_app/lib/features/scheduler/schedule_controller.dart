import 'package:dio/dio.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/models/nemo_models.dart';
import '../../core/network/api_client.dart';
import '../pairing/device_controller.dart';

class ScheduleState {
  const ScheduleState({
    this.items = const [],
    this.filterKind,
    this.loading = false,
    this.syncing = false,
    this.error,
  });

  final List<ScheduleItem> items;
  final ScheduleKind? filterKind;
  final bool loading;
  final bool syncing;
  final String? error;

  List<ScheduleItem> get visibleItems {
    if (filterKind == null) return items;
    return items.where((e) => e.kind == filterKind).toList();
  }

  ScheduleState copyWith({
    List<ScheduleItem>? items,
    ScheduleKind? filterKind,
    bool clearFilter = false,
    bool? loading,
    bool? syncing,
    String? error,
  }) =>
      ScheduleState(
        items: items ?? this.items,
        filterKind: clearFilter ? null : (filterKind ?? this.filterKind),
        loading: loading ?? this.loading,
        syncing: syncing ?? this.syncing,
        error: error,
      );
}

class ScheduleController extends StateNotifier<ScheduleState> {
  ScheduleController({
    required NemoApiClient api,
    required DeviceController deviceCtrl,
  })  : _api = api,
        _deviceCtrl = deviceCtrl,
        _boundId = deviceCtrl.selectedId,
        super(const ScheduleState());

  final NemoApiClient _api;
  final DeviceController _deviceCtrl;
  final String? _boundId;
  bool get _current =>
      mounted && _boundId != null && _boundId == _deviceCtrl.selectedId;

  String? get _deviceId => _current ? _boundId : null;

  void setFilter(ScheduleKind? kind) {
    state = state.copyWith(filterKind: kind, clearFilter: kind == null);
  }

  Future<void> load() async {
    final devId = _deviceId;
    if (devId == null) return;
    state = state.copyWith(loading: true, error: null);
    try {
      final resp = await _api.raw
          .get<Map<String, dynamic>>('/api/v1/devices/$devId/schedules');
      final rawList = (resp.data?['items'] as List<dynamic>?) ?? const [];
      final items = rawList
          .whereType<Map<String, dynamic>>()
          .map(ScheduleItem.fromJson)
          .toList();
      if (!_current) return;
      state = state.copyWith(items: items, loading: false);
    } on DioException catch (e) {
      if (!_current) return;
      state = state.copyWith(
          loading: false, error: _err(e, 'Không tải được lịch trình'));
    }
  }

  Future<bool> create({
    required ScheduleKind kind,
    required String title,
    required Map<String, dynamic> payload,
  }) async {
    final devId = _deviceId;
    if (devId == null) return false;
    state = state.copyWith(syncing: true, error: null);
    try {
      await _api.raw.post<Map<String, dynamic>>(
        '/api/v1/devices/$devId/schedules',
        data: {
          'kind': _wireKind(kind),
          'title': title.trim(),
          'payload': payload,
          'enabled': true,
        },
      );
      if (!_current) return false;
      await load();
      if (!_current) return false;
      await pushBundleToDeskbot();
      if (!_current) return false;
      state = state.copyWith(syncing: false);
      return true;
    } on DioException catch (e) {
      if (!_current) return false;
      state =
          state.copyWith(syncing: false, error: _err(e, 'Không tạo được lịch'));
      return false;
    }
  }

  Future<void> toggleEnabled(ScheduleItem item, bool enabled) async {
    final devId = _deviceId;
    if (devId == null || item.deviceId != devId) return;
    try {
      await _api.raw.put<Map<String, dynamic>>(
        '/api/v1/devices/$devId/schedules/${item.id}',
        data: {'enabled': enabled},
      );
      if (!_current) return;
      await load();
      if (!_current) return;
      if (item.payload.containsKey('calendar_key')) {
        await syncDatedCalendar();
      } else {
        await pushBundleToDeskbot();
      }
    } catch (_) {}
  }

  Future<void> remove(String id) async {
    final devId = _deviceId;
    if (devId == null) return;
    final dated = state.items.any(
        (item) => item.id == id && item.payload.containsKey('calendar_key'));
    try {
      await _api.raw.delete<void>('/api/v1/devices/$devId/schedules/$id');
      if (!_current) return;
      await load();
      if (!_current) return;
      if (dated) {
        await syncDatedCalendar();
      } else {
        await pushBundleToDeskbot();
      }
    } catch (_) {}
  }

  // Import selected dated items. Existing imported occurrences are updated in
  // place, and other schedules on the robot are left intact.
  Future<bool> importCalendar(List<Map<String, dynamic>> rows) async {
    final id = _deviceId;
    if (id == null || state.syncing) return false;
    state = state.copyWith(syncing: true, error: null);
    try {
      final url = '/api/v1/devices/$id/schedules';
      final existing = await _api.raw.get<Map<String, dynamic>>(url);
      final saved = (existing.data?['items'] as List? ?? [])
          .whereType<Map>()
          .map((value) =>
              ScheduleItem.fromJson(Map<String, dynamic>.from(value)));
      final byKey = {
        for (final item in saved)
          if (item.payload['calendar_key'] is String)
            item.payload['calendar_key']: item
      };
      for (final row in rows) {
        if (!_current) return false;
        final timestamp = row['start_ms'] as int;
        final date = DateTime.fromMillisecondsSinceEpoch(timestamp);
        final occurrence = row['recurring'] == true ? ':$timestamp' : '';
        final key = '${row['source_kind']}:${row['id']}$occurrence';
        final data = {
          'kind': 'event',
          'title': row['title'],
          'payload': {
            'calendar_key': key,
            'source_kind': row['source_kind'],
            'start_ms': timestamp,
            'all_day': row['all_day'] == true,
            'date': date.toIso8601String().split('T').first,
            'hour': date.hour,
            'minute': date.minute,
          },
        };
        final previous = byKey[key];
        if (previous != null) {
          await _api.raw
              .put<Map<String, dynamic>>('$url/${previous.id}', data: data);
        } else {
          final response =
              await _api.raw.post<Map<String, dynamic>>(url, data: data);
          final created = response.data?['item'];
          if (created is Map<String, dynamic>)
            byKey[key] = ScheduleItem.fromJson(created);
        }
      }
      if (!_current) return false;
      await load();
      if (!_current) return false;
      return await syncDatedCalendar();
    } catch (_) {
      if (_current)
        state = state.copyWith(
            error: 'Chưa lưu được toàn bộ lịch. Có thể thử đồng bộ lại.');
      return false;
    } finally {
      if (_current) state = state.copyWith(syncing: false);
    }
  }

  Future<bool>? _calendarSync;
  Future<bool> syncDatedCalendar() {
    final previous = _calendarSync;
    if (previous != null) return previous.then((_) => syncDatedCalendar());
    final pending = _syncDatedCalendar();
    _calendarSync = pending;
    return pending.whenComplete(() {
      if (identical(_calendarSync, pending)) _calendarSync = null;
    });
  }

  Future<bool> _syncDatedCalendar() async {
    final id = _deviceId;
    if (id == null) return false;
    try {
      final response = await _api.raw
          .get<Map<String, dynamic>>('/api/v1/devices/$id/schedules/bundle');
      if (!_current || response.data?['device_id'] != id) return false;
      final rows = (response.data?['items'] as List? ?? [])
          .whereType<Map>()
          .where((item) =>
              item['payload'] is Map &&
              item['payload']['start_ms'] is num &&
              item['payload']['start_ms'] >
                  DateTime.now().millisecondsSinceEpoch &&
              item['payload']['all_day'] != true)
          .map((item) => {
                'title': item['title'],
                'payload': {
                  'start_ms': item['payload']['start_ms'],
                  'all_day': item['payload']['all_day'] == true,
                }
              })
          .toList();
      final reply =
          await _deviceCtrl.sendRpc('calendar_sync', params: {'items': rows});
      return _current &&
          reply['ok'] == true &&
          reply['data'] is Map &&
          reply['data']['persisted'] == true;
    } catch (_) {
      return false;
    }
  }

  Future<bool> pushBundleToDeskbot() async {
    final devId = _deviceId;
    if (devId == null) return false;
    try {
      final resp = await _api.raw.get<Map<String, dynamic>>(
        '/api/v1/devices/$devId/schedules/bundle',
      );
      final bundle = resp.data;
      if (_current && bundle != null && bundle['device_id'] == devId) {
        final reply = await _deviceCtrl.sendRpc('schedule_sync', params: {
          'action': 'sync',
          'version': bundle['version'] ?? 1,
          'items': bundle['items'] ?? const [],
        });
        return _current &&
            reply['ok'] == true &&
            reply['data'] is Map &&
            reply['data']['sd_persisted'] == true;
      }
    } catch (_) {
      // Leave the Cloud copy available for a subsequent explicit retry.
    }
    return false;
  }

  static String _wireKind(ScheduleKind k) {
    switch (k) {
      case ScheduleKind.timer:
        return 'timer';
      case ScheduleKind.alarm:
        return 'alarm';
      case ScheduleKind.reminder:
        return 'reminder';
      case ScheduleKind.dailyPlan:
        return 'daily_plan';
      case ScheduleKind.timetable:
        return 'timetable';
      case ScheduleKind.event:
        return 'event';
    }
  }

  String _err(DioException e, String fallback) {
    final data = e.response?.data;
    if (data is Map && data['error'] is String) return data['error'] as String;
    return fallback;
  }
}
