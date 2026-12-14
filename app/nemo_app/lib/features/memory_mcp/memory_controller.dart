import 'package:dio/dio.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/models/nemo_models.dart';
import '../../core/network/api_client.dart';
import '../pairing/device_controller.dart';

class MemoryState {
  const MemoryState({
    this.items = const [],
    this.mcpDeviceId,
    this.loading = false,
    this.syncing = false,
    this.error,
  });

  final List<MemoryItem> items;
  final String? mcpDeviceId;
  final bool loading;
  final bool syncing;
  final String? error;

  MemoryState copyWith({
    List<MemoryItem>? items,
    String? mcpDeviceId,
    bool? loading,
    bool? syncing,
    String? error,
  }) =>
      MemoryState(
        items: items ?? this.items,
        mcpDeviceId: mcpDeviceId ?? this.mcpDeviceId,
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
        super(const MemoryState());

  final NemoApiClient _api;
  final DeviceController _deviceCtrl;

  String? get _deviceId => _deviceCtrl.state.activeDevice?.deviceId;

  Future<void> load() async {
    final devId = _deviceId;
    if (devId == null) return;
    state = state.copyWith(loading: true, error: null);
    try {
      final resp = await _api.raw.get<Map<String, dynamic>>('/api/v1/devices/$devId/memories');
      final rawList = (resp.data?['items'] as List<dynamic>?) ?? const [];
      final items = rawList
          .whereType<Map<String, dynamic>>()
          .map(MemoryItem.fromJson)
          .toList();
      state = state.copyWith(
        items: items,
        mcpDeviceId: resp.data?['mcp_device_id'] as String?,
        loading: false,
      );
    } on DioException catch (e) {
      state = state.copyWith(loading: false, error: _err(e, 'Không tải được ghi nhớ'));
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
      await load();
      state = state.copyWith(syncing: false);
      return true;
    } on DioException catch (e) {
      state = state.copyWith(syncing: false, error: _err(e, 'Không lưu được thông tin'));
      return false;
    }
  }

  Future<void> remove(String memoryId) async {
    final devId = _deviceId;
    if (devId == null) return;
    state = state.copyWith(syncing: true);
    try {
      await _api.raw.delete<void>('/api/v1/devices/$devId/memories/$memoryId');
      await load();
    } finally {
      state = state.copyWith(syncing: false);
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
      await load();
      state = state.copyWith(syncing: false);
      return true;
    } on DioException catch (e) {
      state = state.copyWith(syncing: false, error: _err(e, 'Không cập nhật được thông tin'));
      return false;
    }
  }

  Future<List<Map<String, String>>> fetchAvailableMcpDevices() async {
    final devId = _deviceId;
    if (devId == null) return const [];
    final resp = await _api.raw.get<Map<String, dynamic>>('/api/v1/devices/$devId/memories/mcp-devices');
    final raw = (resp.data?['devices'] as List<dynamic>?) ?? const [];
    return raw
        .whereType<Map<String, dynamic>>()
        .map((d) => {
              'id': (d['id'] as String? ?? '').trim(),
              'name': (d['name'] as String? ?? d['id'] as String? ?? '').trim(),
            })
        .where((d) => d['id']!.isNotEmpty)
        .toList();
  }

  Future<void> syncNow() async {
    final devId = _deviceId;
    if (devId == null) return;
    state = state.copyWith(syncing: true, error: null);
    try {
      await _api.raw.post<Map<String, dynamic>>('/api/v1/devices/$devId/memories/sync');
      await load();
    } on DioException catch (e) {
      state = state.copyWith(error: _err(e, 'Đồng bộ ghi nhớ thất bại'));
    } finally {
      state = state.copyWith(syncing: false);
    }
  }

  Future<bool> linkMcpDevice(String mcpDeviceId) async {
    final devId = _deviceId;
    if (devId == null) return false;
    state = state.copyWith(syncing: true, error: null);
    try {
      await _api.raw.patch<Map<String, dynamic>>(
        '/api/v1/devices/$devId',
        data: {'mcp_device_id': mcpDeviceId.trim()},
      );
      await syncNow();
      return true;
    } on DioException catch (e) {
      state = state.copyWith(syncing: false, error: _err(e, 'Liên kết thất bại'));
      return false;
    }
  }

  String _err(DioException e, String fallback) {
    final data = e.response?.data;
    if (data is Map && data['error'] is String) return data['error'] as String;
    return fallback;
  }
}
