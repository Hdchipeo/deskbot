import 'package:dio/dio.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/models/nemo_models.dart';
import '../../core/network/api_client.dart';
import '../pairing/device_controller.dart';

class MemoryState {
  const MemoryState({
    this.items = const [],
    this.mcpDeviceId,
    this.loaded = false,
    this.loading = false,
    this.syncing = false,
    this.error,
  });

  final List<MemoryItem> items;
  final String? mcpDeviceId;
  final bool loaded;
  final bool loading;
  final bool syncing;
  final String? error;

  MemoryState copyWith({
    List<MemoryItem>? items,
    String? mcpDeviceId,
    bool? loaded,
    bool? loading,
    bool? syncing,
    String? error,
  }) =>
      MemoryState(
        items: items ?? this.items,
        mcpDeviceId: mcpDeviceId ?? this.mcpDeviceId,
        loaded: loaded ?? this.loaded,
        loading: loading ?? this.loading,
        syncing: syncing ?? this.syncing,
        error: error,
      );
}

class MemoryController extends StateNotifier<MemoryState> {
  MemoryController({
    required NemoApiClient api,
    required DeviceController deviceCtrl,
  })  : _api = api,
        _deviceCtrl = deviceCtrl,
        _boundId = deviceCtrl.selectedId,
        super(const MemoryState());

  final NemoApiClient _api;
  final DeviceController _deviceCtrl;
  final String? _boundId;
  bool get _current =>
      mounted && _boundId != null && _boundId == _deviceCtrl.selectedId;

  String? get _deviceId => _current ? _boundId : null;

  Future<void> ensureLoaded() async {
    if (state.loaded || state.loading) return;
    await load();
  }

  Future<void> load() async {
    final devId = _deviceId;
    if (devId == null) return;
    state = state.copyWith(loading: true, error: null);
    try {
      final resp = await _api.raw
          .get<Map<String, dynamic>>('/api/v1/devices/$devId/memories');
      final rawList = (resp.data?['items'] as List<dynamic>?) ?? const [];
      final items = rawList
          .whereType<Map<String, dynamic>>()
          .map(MemoryItem.fromJson)
          .toList();
      if (!_current) return;
      state = MemoryState(
        items: items,
        mcpDeviceId: resp.data?['mcp_device_id'] as String?,
        loaded: true,
        loading: false,
      );
    } on DioException catch (e) {
      if (!_current) return;
      state = state.copyWith(
          loading: false, error: _err(e, 'Không tải được ghi nhớ'));
    }
  }

  Future<bool> create({
    required MemoryCategory category,
    required String content,
  }) async {
    final devId = _deviceId;
    if (devId == null) return false;
    state = state.copyWith(syncing: true, error: null);
    try {
      await _api.raw.post<Map<String, dynamic>>(
        '/api/v1/devices/$devId/memories',
        data: {'category': category.name, 'content': content.trim()},
      );
      if (!_current) return false;
      await load();
      if (!_current) return false;
      state = state.copyWith(syncing: false);
      return true;
    } on DioException catch (e) {
      if (!_current) return false;
      state = state.copyWith(
          syncing: false, error: _err(e, 'Không lưu được thông tin'));
      return false;
    }
  }

  Future<void> remove(String memoryId) async {
    final devId = _deviceId;
    if (devId == null) return;
    state = state.copyWith(syncing: true);
    try {
      await _api.raw.delete<void>('/api/v1/devices/$devId/memories/$memoryId');
      if (!_current) return;
      await load();
    } finally {
      if (_current) state = state.copyWith(syncing: false);
    }
  }

  Future<bool> update({
    required String memoryId,
    required MemoryCategory category,
    required String content,
    required bool enabled,
  }) async {
    final devId = _deviceId;
    if (devId == null) return false;
    state = state.copyWith(syncing: true, error: null);
    try {
      await _api.raw.put<Map<String, dynamic>>(
        '/api/v1/devices/$devId/memories/$memoryId',
        data: {
          'category': category.name,
          'content': content.trim(),
          'enabled': enabled,
        },
      );
      if (!_current) return false;
      await load();
      if (!_current) return false;
      state = state.copyWith(syncing: false);
      return true;
    } on DioException catch (e) {
      if (!_current) return false;
      state = state.copyWith(
          syncing: false, error: _err(e, 'Không cập nhật được thông tin'));
      return false;
    }
  }

  Future<void> syncNow() async {
    final devId = _deviceId;
    if (devId == null) return;
    state = state.copyWith(syncing: true, error: null);
    try {
      await _api.raw
          .post<Map<String, dynamic>>('/api/v1/devices/$devId/memories/sync');
      if (!_current) return;
      await load();
    } on DioException catch (e) {
      if (!_current) return;
      state = state.copyWith(error: _err(e, 'Đồng bộ ghi nhớ thất bại'));
    } finally {
      if (_current) state = state.copyWith(syncing: false);
    }
  }

  String _err(DioException e, String fallback) {
    final data = e.response?.data;
    if (data is Map && data['error'] is String) return data['error'] as String;
    return fallback;
  }
}
