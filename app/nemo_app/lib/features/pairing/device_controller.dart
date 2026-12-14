import 'dart:async';

import 'package:dio/dio.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/models/nemo_models.dart';
import '../../core/network/api_client.dart';
import '../../core/network/ws_client.dart';
import '../../core/storage/token_storage.dart';

class DeviceState {
  const DeviceState({
    this.devices = const [],
    this.activeDeviceId,
    this.wsState = WsConnectionState.disconnected,
    this.telemetry = const {},
    this.loading = false,
    this.error,
  });

  final List<NemoDevice> devices;
  final String? activeDeviceId;
  final WsConnectionState wsState;
  final Map<String, dynamic> telemetry;
  final bool loading;
  final String? error;

  NemoDevice? get activeDevice {
    if (activeDeviceId == null) return devices.isNotEmpty ? devices.first : null;
    for (final d in devices) {
      if (d.deviceId == activeDeviceId) return d;
    }
    return devices.isNotEmpty ? devices.first : null;
  }

  DeviceState copyWith({
    List<NemoDevice>? devices,
    String? activeDeviceId,
    WsConnectionState? wsState,
    Map<String, dynamic>? telemetry,
    bool? loading,
    String? error,
  }) =>
      DeviceState(
        devices: devices ?? this.devices,
        activeDeviceId: activeDeviceId ?? this.activeDeviceId,
        wsState: wsState ?? this.wsState,
        telemetry: telemetry ?? this.telemetry,
        loading: loading ?? this.loading,
        error: error,
      );
}

class DeviceController extends StateNotifier<DeviceState> {
  DeviceController({
    required NemoApiClient api,
    required NemoWsClient ws,
    required TokenStorage storage,
  })  : _api = api,
        _ws = ws,
        _storage = storage,
        super(const DeviceState()) {
    _wsStateSub = _ws.connectionStates.listen((s) {
      state = state.copyWith(wsState: s);
      if (s == WsConnectionState.connected) {
        refreshStatus();
      }
    });
    _wsEventSub = _ws.events.listen((ev) {
      final type = ev['type'] as String? ?? '';
      if (type == 'status_snapshot' && ev['telemetry'] is Map) {
        state = state.copyWith(telemetry: Map<String, dynamic>.from(ev['telemetry'] as Map));
      } else if (type == 'telemetry') {
        final rawData = ev['data'];
        if (rawData is Map) {
          state = state.copyWith(telemetry: Map<String, dynamic>.from(rawData));
        } else {
          state = state.copyWith(telemetry: Map<String, dynamic>.from(ev));
        }
      }
    });
  }

  final NemoApiClient _api;
  final NemoWsClient _ws;
  final TokenStorage _storage;
  StreamSubscription<WsConnectionState>? _wsStateSub;
  StreamSubscription<Map<String, dynamic>>? _wsEventSub;

  Future<void> loadDevices() async {
    state = state.copyWith(loading: true, error: null);
    try {
      final resp = await _api.raw.get<Map<String, dynamic>>('/api/v1/devices');
      final rawList = (resp.data?['devices'] as List<dynamic>?) ?? const [];
      final list = rawList
          .whereType<Map<String, dynamic>>()
          .map(NemoDevice.fromJson)
          .toList();
      final savedId = await _storage.readActiveDeviceId();
      final chosenId = list.any((d) => d.deviceId == savedId)
          ? savedId
          : (list.isNotEmpty ? list.first.deviceId : null);

      state = state.copyWith(
        devices: list,
        activeDeviceId: chosenId,
        loading: false,
      );
      if (chosenId != null) {
        await _ws.connect(chosenId);
      }
    } on DioException catch (e) {
      final data = e.response?.data;
      final msg = (data is Map && data['error'] is String)
          ? data['error'] as String
          : 'Không thể tải danh sách thiết bị';
      state = state.copyWith(loading: false, error: msg);
    }
  }

  Future<void> selectDevice(String deviceId) async {
    await _storage.saveActiveDeviceId(deviceId);
    state = state.copyWith(activeDeviceId: deviceId, telemetry: const {});
    await _ws.connect(deviceId);
  }

  Future<bool> claimDevice({required String code, String name = ''}) async {
    state = state.copyWith(loading: true, error: null);
    try {
      final resp = await _api.raw.post<Map<String, dynamic>>(
        '/api/v1/devices/claim',
        data: {
          'code': code.trim().toUpperCase(),
          if (name.trim().isNotEmpty) 'name': name.trim(),
        },
      );
      final devMap = resp.data?['device'] as Map<String, dynamic>?;
      if (devMap != null) {
        await _storage.saveActiveDeviceId(devMap['device_id'] as String?);
      }
      await loadDevices();
      return true;
    } on DioException catch (e) {
      final data = e.response?.data;
      final msg = (data is Map && data['error'] is String)
          ? data['error'] as String
          : 'Mã ghép nối không hợp lệ hoặc đã hết hạn';
      state = state.copyWith(loading: false, error: msg);
      return false;
    }
  }

  Future<void> refreshStatus() async {
    try {
      final reply = await _ws.sendRpc('get_status');
      final data = reply['data'];
      if (data is Map<String, dynamic>) {
        state = state.copyWith(telemetry: data);
      }
    } catch (_) {
      // Keep last known telemetry snapshot when offline.
    }
  }

  Future<Map<String, dynamic>> sendRpc(
    String cmd, {
    Map<String, dynamic> params = const {},
  }) =>
      _ws.sendRpc(cmd, params: params);

  @override
  void dispose() {
    _wsStateSub?.cancel();
    _wsEventSub?.cancel();
    super.dispose();
  }
}
