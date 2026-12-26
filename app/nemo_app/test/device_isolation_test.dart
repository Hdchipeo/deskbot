import 'dart:async';
import 'dart:convert';
import 'dart:io';

import 'package:dio/dio.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/network/api_client.dart';
import 'package:nemo_app/core/network/ws_client.dart';
import 'package:nemo_app/core/storage/token_storage.dart';
import 'package:nemo_app/features/pairing/device_controller.dart';
import 'package:nemo_app/features/scheduler/schedule_controller.dart';
import 'package:nemo_app/features/phone_bridge/phone_bridge_controller.dart';

class Store extends TokenStorage {
  final saved = <String, String?>{};
  @override
  Future<String?> readActiveDeviceId(String user) async => saved[user];
  @override
  Future<void> saveActiveDeviceId(String user, String? id) async {
    saved[user] = id;
  }
}

void main() {
  test('No implicit target, no automatic phone sharing', () {
    expect(const DeviceState().activeDevice, isNull);
    expect(const PhoneBridgeState().notifyEnabled, isFalse);
    expect(const PhoneBridgeState().mediaSyncEnabled, isFalse);
  });

  test(
      'Switch cancels pending RPC, ignores stale schedules and requires matching live status',
      () async {
    final server = await HttpServer.bind(InternetAddress.loopbackIPv4, 0);
    final readyB = Completer<void>();
    final release = Completer<void>();
    final requested = Completer<void>();
    final commandReceived = Completer<void>();
    final finishCommand = Completer<void>();
    final commands = <String>[];
    server.listen((request) async {
      final id = request.uri.queryParameters['device'];
      final socket = await WebSocketTransformer.upgrade(request);
      socket.listen((raw) async {
        final frame = jsonDecode(raw as String);
        commands.add('$id/${frame["cmd"]}');
        if (frame['cmd'] == 'list_scenarios') {
          commandReceived.complete();
          await finishCommand.future;
        } else if (frame['cmd'] != 'get_status') {
          return;
        }
        if (id == 'bot-b' && !readyB.isCompleted) {
          readyB.complete();
          await release.future;
        }
        socket.add(jsonEncode({
          'type': 'rpc_reply',
          'device_id': id == 'bot-b' ? 'bot-a' : 'bot-b',
          'req_id': frame['req_id'],
          'ok': true,
          'data': {'board': 'wrong'}
        }));
        socket.add(jsonEncode({
          'type': 'rpc_reply',
          'device_id': id,
          'req_id': frame['req_id'],
          'ok': true,
          'data': {'board': id}
        }));
      });
    });
    final api = NemoApiClient(
        readAccessToken: () async => 'test',
        refreshAccessToken: () async => null);
    final schedule = Completer<void>();
    final unlinked = <String>[];
    api.raw.interceptors.add(InterceptorsWrapper(onRequest: (opts, h) async {
      if (opts.method == 'DELETE') {
        unlinked.add(opts.path);
        h.resolve(Response(requestOptions: opts, data: {'ok': true}));
      } else if (opts.path.endsWith('bundle')) {
        requested.complete();
        await schedule.future;
        h.resolve(Response(
            requestOptions: opts,
            data: <String, dynamic>{'device_id': 'bot-a', 'items': []}));
      } else {
        h.resolve(Response(requestOptions: opts, data: <String, dynamic>{
          'devices': [
            for (final id in ['bot-a', 'bot-b'])
              <String, dynamic>{'device_id': id}
          ]
        }));
      }
    }));
    final ws = NemoWsClient(
        readAccessToken: () async => 'test',
        wsBaseUrl: 'ws://127.0.0.1:${server.port}');
    final store = Store()..saved['another'] = 'bot-a';
    final ctrl =
        DeviceController(userId: 'owner', api: api, ws: ws, storage: store);
    DeviceState snapshot = const DeviceState();
    ctrl.addListener((s) => snapshot = s);
    addTearDown(() async {
      ctrl.dispose();
      await ws.dispose();
      await server.close(force: true);
    });
    await ctrl.loadDevices();
    expect(ctrl.selectedId, isNull);
    await ctrl.selectDevice('unknown');
    expect(ctrl.selectedId, isNull);
    await ctrl.selectDevice('bot-a');
    await ctrl.stream
        .firstWhere((s) => s.ready)
        .timeout(const Duration(seconds: 3));
    final old = ScheduleController(api: api, deviceCtrl: ctrl);
    final bundle = old.pushBundleToDeskbot();
    await requested.future;
    final pending =
        expectLater(ctrl.sendRpc('play_scenario'), throwsStateError);
    await ctrl.selectDevice('bot-b');
    await pending;
    await readyB.future;
    expect(snapshot.telemetry, isEmpty);
    await expectLater(ctrl.sendRpc('stop_scenario'), throwsStateError);
    release.complete();
    await ctrl.stream
        .firstWhere((s) => s.ready)
        .timeout(const Duration(seconds: 3));
    schedule.complete();
    await bundle;
    old.dispose();
    expect(snapshot.telemetry['board'], 'bot-b');
    expect(commands.where((c) => c.startsWith('bot-b/')), ['bot-b/get_status']);
    for (var i = 0; i < 100; ++i) {
      final target = i.isEven ? 'bot-a' : 'bot-b';
      final next =
          ctrl.stream.firstWhere((s) => s.ready && s.activeDeviceId == target);
      await ctrl.selectDevice(target);
      final verified = await next.timeout(const Duration(seconds: 3));
      expect(verified.telemetry['board'], target);
    }
    expect(store.saved, {'owner': 'bot-b', 'another': 'bot-a'});
    final generation = ws.generation;
    expect(await ctrl.unlinkDevice('unknown'), isFalse);
    final list = ctrl.sendRpc('list_scenarios');
    await commandReceived.future.timeout(const Duration(seconds: 3));
    expect(await ctrl.unlinkDevice('bot-a'), isTrue);
    finishCommand.complete();
    expect((await list)['device_id'], 'bot-b');
    expect(ctrl.selectedId, 'bot-b');
    expect(ws.generation, generation);
    expect(snapshot.devices.map((d) => d.deviceId), ['bot-b']);
    expect(await ctrl.unlinkDevice('bot-b'), isTrue);
    expect(ctrl.selectedId, isNull);
    expect(ws.deviceId, isNull);
    expect(snapshot.devices, isEmpty);
    expect(store.saved, {'owner': null, 'another': 'bot-a'});
    expect(unlinked, ['/api/v1/devices/bot-a', '/api/v1/devices/bot-b']);
  });
}
