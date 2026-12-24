import 'dart:async';
import 'dart:convert';
import 'dart:math';

import 'package:web_socket_channel/web_socket_channel.dart';

import '../config/app_config.dart';
import 'api_client.dart';

enum WsConnectionState { disconnected, connecting, connected }

/// Auto-reconnecting WebSocket client for DeskbotSessionDO RPC and live events.
class NemoWsClient {
  NemoWsClient({
    required this.readAccessToken,
    this.refreshAccessToken,
    String? wsBaseUrl,
  }) : wsBaseUrl = wsBaseUrl ?? AppConfig.resolvedWsBaseUrl;

  final Future<String?> Function() readAccessToken;
  final Future<String?> Function()? refreshAccessToken;
  final String wsBaseUrl;

  final _stateController =
      StreamController<WsConnectionState>.broadcast(sync: true);
  final _eventController =
      StreamController<Map<String, dynamic>>.broadcast(sync: true);
  final Map<String, Completer<Map<String, dynamic>>> _pendingRpcs = {};

  Stream<WsConnectionState> get connectionStates => _stateController.stream;
  Stream<Map<String, dynamic>> get events => _eventController.stream;

  WebSocketChannel? _channel;
  StreamSubscription<dynamic>? _sub;
  Timer? _heartbeatTimer;
  Timer? _reconnectTimer;
  Timer? _pongWatchdogTimer;
  Timer? _tokenTimer;
  DateTime? _lastRxAt;
  String? _activeDeviceId;
  bool _disposed = false;
  bool _isConnected = false;
  bool _isConnecting = false;
  bool _refreshedForAttempt = false;
  final _nonce = Random.secure().nextInt(1 << 30).toRadixString(36);
  String? get deviceId => _activeDeviceId;
  int get generation => _connGen;

  Future<void> disconnect() async {
    ++_connGen;
    _activeDeviceId = null;
    _reconnectTimer?.cancel();
    _failPendingRpcs('Device deselected');
    await _closeSocketOnly();
  }

  int _reqSeq = 0;
  int _reconnectAttempt = 0;
  int _connGen = 0;

  Future<void> connect(String deviceId) async {
    if (_disposed) return;
    if (_activeDeviceId == deviceId && (_isConnected || _isConnecting)) {
      return;
    }
    _failPendingRpcs('Device changed');
    _activeDeviceId = deviceId;
    _reconnectTimer?.cancel();
    _reconnectTimer = null;
    _reconnectAttempt = 0;
    _refreshedForAttempt = false;
    await _openSocket();
  }

  Future<void> _openSocket() async {
    if (_disposed || _activeDeviceId == null) return;
    final gen = ++_connGen;
    _reconnectTimer?.cancel();
    _reconnectTimer = null;
    await _closeSocketOnly();
    if (gen != _connGen || _disposed || _activeDeviceId == null) return;

    _isConnecting = true;
    _isConnected = false;
    _stateController.add(WsConnectionState.connecting);

    String? token;
    try {
      token = await readAccessToken().timeout(AppConfig.receiveTimeout);
    } catch (_) {
      _scheduleReconnect(gen);
      return;
    }
    if (gen != _connGen || _disposed || _activeDeviceId == null) return;

    if (token == null || token.isEmpty) {
      _scheduleReconnect(gen);
      return;
    }
    final uri = Uri.parse(
      '$wsBaseUrl/ws/client?device=${Uri.encodeQueryComponent(_activeDeviceId!)}',
    );
    final channel = WebSocketChannel.connect(
      uri,
      protocols: ['bearer.$token'],
    );
    _channel = channel;

    try {
      await channel.ready.timeout(AppConfig.connectTimeout);
    } catch (_) {
      if (gen == _connGen) _isConnecting = false;
      try {
        await channel.sink.close().timeout(const Duration(seconds: 2));
      } catch (_) {}
      if (identical(_channel, channel)) _channel = null;
      if (gen != _connGen || _disposed) return;
      if (!_refreshedForAttempt && refreshAccessToken != null) {
        _refreshedForAttempt = true;
        String? next;
        try {
          next = await refreshAccessToken!().timeout(AppConfig.receiveTimeout);
        } catch (_) {}
        if (gen == _connGen && !_disposed && next != null && next.isNotEmpty) {
          await _openSocket();
          return;
        }
      }
      _scheduleReconnect(gen);
      return;
    }

    if (gen != _connGen || _disposed) {
      try {
        await channel.sink.close().timeout(const Duration(seconds: 2));
      } catch (_) {}
      return;
    }

    _isConnecting = false;
    _isConnected = true;
    _lastRxAt = DateTime.now();
    _reconnectAttempt = 0;
    _refreshedForAttempt = false;
    _stateController.add(WsConnectionState.connected);
    _tokenTimer?.cancel();
    final expiry = NemoApiClient.tokenExpiry(token);
    if (expiry != null) {
      final delay =
          expiry.difference(DateTime.now()) - const Duration(seconds: 45);
      _tokenTimer =
          Timer(delay.isNegative ? const Duration(seconds: 1) : delay, () {
        if (gen == _connGen) _forceReconnect();
      });
    }

    _heartbeatTimer = Timer.periodic(AppConfig.wsHeartbeatInterval, (_) {
      final lastRx = _lastRxAt;
      if (lastRx != null &&
          DateTime.now().difference(lastRx) > const Duration(seconds: 45)) {
        _forceReconnect();
        return;
      }
      try {
        _sendRaw({'type': 'ping', 'ts': DateTime.now().millisecondsSinceEpoch});
      } catch (_) {
        _forceReconnect();
      }
    });

    _sub = channel.stream.listen(
      (raw) {
        if (gen == _connGen && identical(_channel, channel) && !_disposed) {
          _onMessage(raw);
        }
      },
      onError: (_) => _scheduleReconnect(gen),
      onDone: () => _scheduleReconnect(gen),
      cancelOnError: true,
    );
  }

  /// Called when the app returns from background so dead/zombie iOS sockets recover immediately.
  Future<void> onAppResumed() async {
    if (_disposed || _activeDeviceId == null) return;
    if (!_isConnected && !_isConnecting) {
      _reconnectTimer?.cancel();
      _reconnectTimer = null;
      _reconnectAttempt = 0;
      await _openSocket();
      return;
    }
    if (_isConnected) {
      _pongWatchdogTimer?.cancel();
      try {
        _sendRaw({'type': 'ping', 'ts': DateTime.now().millisecondsSinceEpoch});
      } catch (_) {
        _forceReconnect();
        return;
      }
      _pongWatchdogTimer = Timer(const Duration(seconds: 3), _forceReconnect);
    }
  }

  void _forceReconnect() {
    if (_disposed || _activeDeviceId == null) return;
    _pongWatchdogTimer?.cancel();
    _pongWatchdogTimer = null;
    _reconnectTimer?.cancel();
    _reconnectTimer = null;
    _failPendingRpcs('WebSocket reconnecting');
    _reconnectAttempt = 0;
    _openSocket();
  }

  void _onMessage(dynamic raw) {
    _lastRxAt = DateTime.now();
    _pongWatchdogTimer?.cancel();
    _pongWatchdogTimer = null;
    if (raw is! String) return;
    try {
      final decoded = jsonDecode(raw);
      if (decoded is! Map<String, dynamic>) return;
      if (decoded['device_id'] != null &&
          decoded['device_id'] != _activeDeviceId) {
        return;
      }
      final type = decoded['type'] as String? ?? '';
      if (type == 'rpc_reply') {
        final reqId = decoded['req_id'] as String?;
        final completer = reqId != null ? _pendingRpcs.remove(reqId) : null;
        if (completer != null && !completer.isCompleted) {
          completer.complete(decoded);
        }
        return;
      }
      _eventController.add(decoded);
    } catch (_) {
      // Ignore malformed frames cleanly.
    }
  }

  Future<Map<String, dynamic>> sendRpc(
    String cmd, {
    Map<String, dynamic> params = const {},
    Duration timeout = AppConfig.rpcTimeout,
  }) async {
    if (_channel == null || !_isConnected) {
      throw StateError('WebSocket is not connected');
    }
    final reqId = 'mob_${_nonce}_${++_reqSeq}';
    final completer = Completer<Map<String, dynamic>>();
    _pendingRpcs[reqId] = completer;

    try {
      _sendRaw({
        'type': 'rpc',
        'device_id': _activeDeviceId,
        'req_id': reqId,
        'cmd': cmd,
        'params': params,
      });
    } catch (_) {
      _pendingRpcs.remove(reqId);
      _scheduleReconnect(_connGen);
      rethrow;
    }

    return completer.future.timeout(
      timeout,
      onTimeout: () {
        _pendingRpcs.remove(reqId);
        final lastRx = _lastRxAt;
        if (lastRx == null ||
            DateTime.now().difference(lastRx) > const Duration(seconds: 45)) {
          _forceReconnect();
        }
        throw TimeoutException(
            'RPC $cmd timed out after ${timeout.inSeconds}s');
      },
    );
  }

  void _sendRaw(Map<String, dynamic> frame) {
    _channel?.sink.add(jsonEncode(frame));
  }

  void _scheduleReconnect(int gen) {
    if (gen != _connGen || _disposed || _activeDeviceId == null) return;
    _isConnected = false;
    _isConnecting = false;
    _failPendingRpcs('WebSocket disconnected');
    _stateController.add(WsConnectionState.disconnected);
    _tokenTimer?.cancel();
    _tokenTimer = null;
    _heartbeatTimer?.cancel();
    _heartbeatTimer = null;
    _pongWatchdogTimer?.cancel();
    _pongWatchdogTimer = null;
    _reconnectTimer?.cancel();
    _sub?.cancel();
    _sub = null;
    _channel?.sink.close();
    _channel = null;

    final backoffSec = (1 << _reconnectAttempt.clamp(0, 5)).clamp(1, 30);
    _reconnectAttempt = (_reconnectAttempt + 1).clamp(0, 5);
    _reconnectTimer = Timer(Duration(seconds: backoffSec), _openSocket);
  }

  void _failPendingRpcs(String reason) {
    final entries =
        Map<String, Completer<Map<String, dynamic>>>.from(_pendingRpcs);
    _pendingRpcs.clear();
    for (final c in entries.values) {
      if (!c.isCompleted) {
        c.completeError(StateError(reason));
      }
    }
  }

  Future<void> _closeSocketOnly() async {
    _isConnected = false;
    _isConnecting = false;
    _tokenTimer?.cancel();
    _tokenTimer = null;
    _heartbeatTimer?.cancel();
    _heartbeatTimer = null;
    _pongWatchdogTimer?.cancel();
    _pongWatchdogTimer = null;
    final oldSub = _sub;
    final oldSocket = _channel;
    _sub = null;
    _channel = null;
    try {
      await oldSub?.cancel().timeout(const Duration(seconds: 2));
    } catch (_) {}
    try {
      await oldSocket?.sink.close().timeout(const Duration(seconds: 2));
    } catch (_) {}
  }

  Future<void> dispose() async {
    _disposed = true;
    _pongWatchdogTimer?.cancel();
    _pongWatchdogTimer = null;
    _reconnectTimer?.cancel();
    _failPendingRpcs('Client disposed');
    await _closeSocketOnly();
    await _stateController.close();
    await _eventController.close();
  }
}
