import 'dart:async';
import 'dart:convert';
import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/network/ws_client.dart';

void main() {
  test(
      'real local WebSocket reconnects and routes RPC replies after disconnect',
      () async {
    final server = await HttpServer.bind(InternetAddress.loopbackIPv4, 0);
    final sockets = <WebSocket>[];
    final subscriptions = <StreamSubscription>[];
    final serverSub = server.listen((request) async {
      final socket = await WebSocketTransformer.upgrade(request,
          protocolSelector: (protocols) => protocols.first);
      sockets.add(socket);
      subscriptions.add(socket.listen((message) {
        final frame = jsonDecode(message as String) as Map;
        if (frame['type'] == 'ping') {
          socket.add(jsonEncode({'type': 'pong'}));
          return;
        }
        socket.add(jsonEncode({
          'type': 'rpc_reply',
          'req_id': frame['req_id'],
          'device_id': frame['device_id'],
          'ok': true,
          'data': {'test': true}
        }));
      }));
    });
    final client = NemoWsClient(
      readAccessToken: () async => 'fake-token',
      wsBaseUrl: 'ws://127.0.0.1:${server.port}',
    );
    try {
      await client.connect('deskbot-01');
      expect((await client.sendRpc('get_status'))['ok'], true);
      final recovered = client.connectionStates
          .firstWhere((state) => state == WsConnectionState.connected);
      await sockets.first.close();
      await recovered.timeout(const Duration(seconds: 6));
      expect(sockets.length, 2);
      expect((await client.sendRpc('get_status'))['device_id'], 'deskbot-01');
      await client.onAppResumed();
    } finally {
      await client.dispose();
      for (final sub in subscriptions) {
        await sub.cancel();
      }
      await serverSub.cancel();
      await server.close(force: true);
    }
  });
}
