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
      await pushBundleToDeskbot();
    } catch (_) {}
  }

  Future<void> remove(String id) async {
    final devId = _deviceId;
    if (devId == null) return;
    try {
      await _api.raw.delete<void>('/api/v1/devices/$devId/schedules/$id');
      if (!_current) return;
      await load();
      if (!_current) return;
      await pushBundleToDeskbot();
    } catch (_) {}
  }

  Future<void> pushBundleToDeskbot() async {
    final devId = _deviceId;
    if (devId == null) return;
    try {
      final resp = await _api.raw.get<Map<String, dynamic>>(
        '/api/v1/devices/$devId/schedules/bundle',
      );
      final bundle = resp.data;
      if (_current && bundle != null && bundle['device_id'] == devId) {
        await _deviceCtrl.sendRpc('schedule_sync', params: {
          'action': 'sync',
          'version': bundle['version'] ?? 1,
          'items': bundle['items'] ?? const [],
        });
      }
    } catch (_) {
      // Cloud D1 remains authoritative; Deskbot syncs when online.
    }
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
