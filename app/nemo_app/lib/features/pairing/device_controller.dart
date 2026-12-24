import 'dart:async';

import 'package:dio/dio.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/config/app_config.dart';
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
    this.ready = false,
    this.loading = false,
    this.error,
  });

  final List<NemoDevice> devices;
  final String? activeDeviceId;
  final WsConnectionState wsState;
  final Map<String, dynamic> telemetry;
  final bool ready;
  final bool loading;
  final String? error;

  NemoDevice? get activeDevice {
    if (activeDeviceId == null) return null;
    for (final d in devices) {
      if (d.deviceId == activeDeviceId) return d;
    }
    return null;
  }

  DeviceState copyWith({
    List<NemoDevice>? devices,
    String? activeDeviceId,
    WsConnectionState? wsState,
    Map<String, dynamic>? telemetry,
    bool? ready,
    bool? loading,
    String? error,
  }) =>
      DeviceState(
        devices: devices ?? this.devices,
        activeDeviceId: activeDeviceId ?? this.activeDeviceId,
        wsState: wsState ?? this.wsState,
        telemetry: telemetry ?? this.telemetry,
        ready: ready ?? this.ready,
        loading: loading ?? this.loading,
        error: error,
      );
}

class DeviceController extends StateNotifier<DeviceState> {
  DeviceController({
    required this.userId,
    required NemoApiClient api,
    required NemoWsClient ws,
    required TokenStorage storage,
  })  : _api = api,
        _ws = ws,
        _storage = storage,
        super(const DeviceState()) {
    _wsStateSub = _ws.connectionStates.listen((s) {
      if (!mounted || _ws.deviceId != state.activeDeviceId) return;
      _probing = false;
      state = state.copyWith(wsState: s, ready: false, telemetry: const {});
      if (s == WsConnectionState.connected) {
        refreshStatus();
      }
    });
    _wsEventSub = _ws.events.listen((ev) {
      final type = ev['type'] as String? ?? '';
      if (!mounted || _ws.deviceId != state.activeDeviceId) return;
      if (type == 'presence') {
        state = state.copyWith(ready: false, telemetry: const {});
        ++_probe;
        _probing = false;
        if (ev['online'] == true) refreshStatus();
      } else if (type == 'telemetry' && !state.ready && !_probing) {
        refreshStatus();
      } else if (type == 'telemetry' && state.ready) {
        final rawData = ev['data'];
        if (rawData is Map) {
          state = state.copyWith(telemetry: Map<String, dynamic>.from(rawData));
        } else {
          state = state.copyWith(telemetry: Map<String, dynamic>.from(ev));
        }
      }
    });
  }

  final String userId;
  int _selection = 0;
  int _probe = 0;
  bool _probing = false;
  bool _unlinking = false;
  String? get selectedId => mounted ? state.activeDeviceId : null;

  final NemoApiClient _api;
  final NemoWsClient _ws;
  final TokenStorage _storage;
  StreamSubscription<WsConnectionState>? _wsStateSub;
  StreamSubscription<Map<String, dynamic>>? _wsEventSub;

  Future<void> loadDevices({String? preferred}) async {
    final epoch = ++_selection;
    state = state.copyWith(loading: true, error: null);
    try {
      final resp = await _api.raw.get<Map<String, dynamic>>('/api/v1/devices');
      final rawList = (resp.data?['devices'] as List<dynamic>?) ?? const [];
      final list = rawList
          .whereType<Map<String, dynamic>>()
          .map(NemoDevice.fromJson)
          .toList();
      final savedId = preferred ?? await _storage.readActiveDeviceId(userId);
      if (!mounted || epoch != _selection) return;
      final chosenId = list.any((d) => d.deviceId == savedId)
          ? savedId
          : (savedId == null && list.length == 1 ? list.single.deviceId : null);
      if (chosenId == null) {
        state = DeviceState(devices: list);
        await _ws.disconnect();
      } else {
        await _activate(chosenId, list);
      }
    } on DioException catch (e) {
      if (!mounted || epoch != _selection) return;
      final data = e.response?.data;
      final msg = (data is Map && data['error'] is String)
          ? data['error'] as String
          : 'Không thể tải danh sách thiết bị';
      state = state.copyWith(loading: false, error: msg);
    }
  }

  Future<void> selectDevice(String deviceId) async {
    if (!mounted ||
        !state.devices.any((d) => d.deviceId == deviceId) ||
        state.activeDeviceId == deviceId) {
      return;
    }
    await _activate(deviceId, state.devices);
  }

  Future<void> _activate(String id, List<NemoDevice> devices) async {
    ++_selection;
    ++_probe;
    if (state.activeDeviceId == id) {
      state = state.copyWith(devices: devices, loading: false);
    } else {
      state = DeviceState(devices: devices, activeDeviceId: id);
    }
    await Future.wait(
        [_ws.connect(id), _storage.saveActiveDeviceId(userId, id)]);
  }

  Future<bool> claimDevice({required String code, String name = ''}) async {
    final epoch = _selection;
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
      if (!mounted || epoch != _selection) return false;
      await loadDevices(preferred: devMap?['device_id'] as String?);
      return mounted && state.activeDeviceId == devMap?['device_id'];
    } on DioException catch (e) {
      if (!mounted || epoch != _selection) return false;
      final data = e.response?.data;
      final msg = (data is Map && data['error'] is String)
          ? data['error'] as String
          : 'Mã ghép nối không hợp lệ hoặc đã hết hạn';
      state = state.copyWith(loading: false, error: msg);
      return false;
    }
  }

  /// Unlink exactly one owned device. Switch sockets only if it was selected.
  Future<bool> unlinkDevice(String id, {bool allowTransfer = true}) async {
    if (!mounted || _unlinking || !state.devices.any((d) => d.deviceId == id)) {
      return false;
    }
    _unlinking = true;
    try {
      final response = await _api.raw.delete<Map<String, dynamic>>(
        '/api/v1/devices/${Uri.encodeComponent(id)}',
        queryParameters: allowTransfer ? const {'allow_transfer': '1'} : null,
      );
      if (response.data?['ok'] != true) {
        if (mounted) {
          state = state.copyWith(error: 'Không thể hủy liên kết thiết bị');
        }
        return false;
      }
      if (!mounted) return true;
      final remaining = state.devices.where((d) => d.deviceId != id).toList();
      ++_selection;
      if (state.activeDeviceId != id) {
        state = state.copyWith(devices: remaining, loading: false);
        return true;
      }
      ++_probe;
      _probing = false;
      state = DeviceState(devices: remaining);
      final epoch = _selection;
      await _ws.disconnect();
      if (!mounted || epoch != _selection) return true;
      if (remaining.length == 1) {
        await _activate(remaining.single.deviceId, remaining);
      } else {
        await _storage.saveActiveDeviceId(userId, null);
      }
      return true;
    } on DioException catch (e) {
      if (mounted) {
        final data = e.response?.data;
        state = state.copyWith(
            error: data is Map && data['error'] is String
                ? data['error'] as String
                : 'Không thể hủy liên kết thiết bị');
      }
      return false;
    } finally {
      _unlinking = false;
    }
  }

  Future<void> refreshStatus() async {
    final id = selectedId;
    if (id == null || id != _ws.deviceId) return;
    final generation = _ws.generation;
    final probe = ++_probe;
    _probing = true;
    bool current() =>
        mounted &&
        probe == _probe &&
        selectedId == id &&
        generation == _ws.generation;
    try {
      final reply = await _ws.sendRpc('get_status');
      if (!current()) return;
      final data = reply['data'];
      if (reply['ok'] != true ||
          reply['device_id'] != id ||
          data is! Map<String, dynamic> ||
          (data['device_id'] != null && data['device_id'] != id)) {
        throw StateError('Wrong or offline device');
      }
      state = state.copyWith(telemetry: data, ready: true);
    } catch (_) {
      if (current()) state = state.copyWith(ready: false, telemetry: const {});
    } finally {
      if (mounted && probe == _probe) _probing = false;
    }
  }

  Future<Map<String, dynamic>> sendRpc(
    String cmd, {
    Map<String, dynamic> params = const {},
    Duration? timeout,
  }) async {
    final id = selectedId;
    // Editing another device changes the list, not this socket session.
    final generation = _ws.generation;
    if (id == null || !state.ready || _ws.deviceId != id) {
      throw StateError('Deskbot chưa sẵn sàng');
    }
    final reply = await _ws.sendRpc(
      cmd,
      params: params,
      timeout: timeout ?? AppConfig.rpcTimeout,
    );
    if (!mounted ||
        selectedId != id ||
        generation != _ws.generation ||
        reply['device_id'] != id) {
      throw StateError('Phiên Deskbot đã đổi');
    }
    return reply;
  }

  @override
  void dispose() {
    _wsStateSub?.cancel();
    _wsEventSub?.cancel();
    super.dispose();
  }
}
