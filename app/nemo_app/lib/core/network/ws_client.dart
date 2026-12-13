import 'dart:async';
import 'dart:convert';

import 'package:web_socket_channel/web_socket_channel.dart';

import '../config/app_config.dart';

enum WsConnectionState { disconnected, connecting, connected }

/// Auto-reconnecting WebSocket client for DeskbotSessionDO RPC and live events.
class NemoWsClient {
  NemoWsClient({
    required this.readAccessToken,
    this.wsBaseUrl = AppConfig.wsBaseUrl,
  });

  final Future<String?> Function() readAccessToken;
  final String wsBaseUrl;

  final _stateController = StreamController<WsConnectionState>.broadcast();
  final _eventController = StreamController<Map<String, dynamic>>.broadcast();
  final Map<String, Completer<Map<String, dynamic>>> _pendingRpcs = {};

  Stream<WsConnectionState> get connectionStates => _stateController.stream;
  Stream<Map<String, dynamic>> get events => _eventController.stream;

  WebSocketChannel? _channel;
  StreamSubscription<dynamic>? _sub;
  Timer? _heartbeatTimer;
  Timer? _reconnectTimer;
  String? _activeDeviceId;
  bool _disposed = false;
  int _reqSeq = 0;
  int _reconnectAttempt = 0;

  Future<void> connect(String deviceId) async {
    _activeDeviceId = deviceId;
    _reconnectAttempt = 0;
    await _openSocket();
  }

  Future<void> _openSocket() async {
    if (_disposed || _activeDeviceId == null) return;
    await _closeSocketOnly();
    _stateController.add(WsConnectionState.connecting);

    final token = await readAccessToken();
    final uri = Uri.parse(
      '$wsBaseUrl/ws/client?device=${Uri.encodeQueryComponent(_activeDeviceId!)}',
    );
    final channel = WebSocketChannel.connect(
      uri,
      protocols: token != null && token.isNotEmpty ? ['bearer.$token'] : null,
    );
    _channel = channel;
    _stateController.add(WsConnectionState.connected);

    _heartbeatTimer = Timer.periodic(AppConfig.wsHeartbeatInterval, (_) {
      _sendRaw({'type': 'ping', 'ts': DateTime.now().millisecondsSinceEpoch});
    });

    _sub = channel.stream.listen(
      _onMessage,
      onError: (_) => _scheduleReconnect(),
      onDone: _scheduleReconnect,
      cancelOnError: true,
    );
    _reconnectAttempt = 0;
  }

  void _onMessage(dynamic raw) {
    if (raw is! String) return;
    try {
      final decoded = jsonDecode(raw);
      if (decoded is! Map<String, dynamic>) return;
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
    if (_channel == null) {
      throw StateError('WebSocket is not connected');
    }
    final reqId = 'mob_${++_reqSeq}';
    final completer = Completer<Map<String, dynamic>>();
    _pendingRpcs[reqId] = completer;

    _sendRaw({
      'type': 'rpc',
      'req_id': reqId,
      'cmd': cmd,
      'params': params,
    });

    return completer.future.timeout(
      timeout,
      onTimeout: () {
        _pendingRpcs.remove(reqId);
        throw TimeoutException('RPC $cmd timed out after ${timeout.inSeconds}s');
      },
    );
  }

  void _sendRaw(Map<String, dynamic> frame) {
    _channel?.sink.add(jsonEncode(frame));
  }

  void _scheduleReconnect() {
    if (_disposed || _activeDeviceId == null) return;
    _failPendingRpcs('WebSocket disconnected');
    _stateController.add(WsConnectionState.disconnected);
    _heartbeatTimer?.cancel();
    _reconnectTimer?.cancel();

    final backoffSec = (1 << _reconnectAttempt).clamp(1, 30);
    _reconnectAttempt++;
    _reconnectTimer = Timer(Duration(seconds: backoffSec), _openSocket);
  }

  void _failPendingRpcs(String reason) {
    final entries = Map<String, Completer<Map<String, dynamic>>>.from(_pendingRpcs);
    _pendingRpcs.clear();
    for (final c in entries.values) {
      if (!c.isCompleted) {
        c.completeError(StateError(reason));
      }
    }
  }

  Future<void> _closeSocketOnly() async {
    _heartbeatTimer?.cancel();
    _heartbeatTimer = null;
    await _sub?.cancel();
    _sub = null;
    await _channel?.sink.close();
    _channel = null;
  }

  Future<void> dispose() async {
    _disposed = true;
    _reconnectTimer?.cancel();
    _failPendingRpcs('Client disposed');
    await _closeSocketOnly();
    await _stateController.close();
    await _eventController.close();
  }
}
