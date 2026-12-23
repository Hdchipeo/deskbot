import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:flutter_secure_storage/flutter_secure_storage.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/models/nemo_models.dart';
import 'package:nemo_app/core/network/ws_client.dart';
import 'package:nemo_app/core/providers/app_providers.dart';
import 'package:nemo_app/features/pairing/device_controller.dart';
import 'package:nemo_app/features/voice_chat/voice_chat_controller.dart';
import 'package:nemo_app/features/voice_chat/voice_chat_screen.dart';

class _FakeDeviceController extends DeviceController {
  _FakeDeviceController(Ref ref)
      : super(
          userId: 'u1',
          api: ref.read(apiClientProvider),
          ws: ref.read(wsClientProvider),
          storage: ref.read(tokenStorageProvider),
        ) {
    state = const DeviceState(
      devices: [
        NemoDevice(deviceId: 'deskbot-01', name: 'Nemo Bàn', online: true),
      ],
      activeDeviceId: 'deskbot-01',
      ready: true,
    );
  }
}

class _FakeWsClient extends NemoWsClient {
  _FakeWsClient() : super(readAccessToken: () async => null);
  final _ctrl = StreamController<Map<String, dynamic>>.broadcast(sync: true);

  @override
  Stream<Map<String, dynamic>> get events => _ctrl.stream;

  void emit(Map<String, dynamic> ev) => _ctrl.add(ev);

  @override
  Future<void> dispose() async {
    await _ctrl.close();
    await super.dispose();
  }
}

void main() {
  testWidgets(
      'renders iMessage bubbles, timestamp divider, and interrupted label',
      (tester) async {
    FlutterSecureStorage.setMockInitialValues({});
    final ws = _FakeWsClient();
    addTearDown(ws.dispose);
    final baseMs = DateTime(2026, 12, 23, 14, 30).millisecondsSinceEpoch;

    await tester.pumpWidget(
      ProviderScope(
        overrides: [
          wsClientProvider.overrideWithValue(ws),
          deviceControllerProvider
              .overrideWith((ref) => _FakeDeviceController(ref)),
          voiceChatControllerProvider.overrideWith(
            (ref) => VoiceChatController(
              deviceId: 'deskbot-01',
              ws: ws,
              fetcher: (id, {int limit = 60, int? before}) async => (
                messages: [
                  VoiceTranscriptMessage(
                    id: 's1_1_user',
                    deviceId: 'deskbot-01',
                    sessionId: 'sess_0001',
                    role: 'user',
                    text: 'Chào Nemo hôm nay thế nào?',
                    createdAtMs: baseMs,
                  ),
                  VoiceTranscriptMessage(
                    id: 's1_2_assistant',
                    deviceId: 'deskbot-01',
                    sessionId: 'sess_0001',
                    role: 'assistant',
                    text: 'Mình rất khỏe, cảm ơn bạn!',
                    interrupted: true,
                    createdAtMs: baseMs + 4000,
                  ),
                ],
                hasMore: false,
              ),
            ),
          ),
        ],
        child: const MaterialApp(home: Scaffold(body: VoiceChatScreen())),
      ),
    );
    await tester.pumpAndSettle();

    expect(find.text('Chào Nemo hôm nay thế nào?'), findsOneWidget);
    expect(find.text('Mình rất khỏe, cảm ơn bạn!'), findsOneWidget);
    expect(find.text('Đã ngắt lời'), findsOneWidget);
    expect(find.text('Đang đồng bộ trực tiếp'), findsOneWidget);
  });

  testWidgets(
      'appends live WS voice_transcript, deduplicates by id, and ignores other devices',
      (tester) async {
    FlutterSecureStorage.setMockInitialValues({});
    final ws = _FakeWsClient();
    addTearDown(ws.dispose);
    final nowMs = DateTime.now().millisecondsSinceEpoch;

    await tester.pumpWidget(
      ProviderScope(
        overrides: [
          wsClientProvider.overrideWithValue(ws),
          deviceControllerProvider
              .overrideWith((ref) => _FakeDeviceController(ref)),
          voiceChatControllerProvider.overrideWith(
            (ref) => VoiceChatController(
              deviceId: 'deskbot-01',
              ws: ws,
              fetcher: (id, {int limit = 60, int? before}) async =>
                  (messages: const <VoiceTranscriptMessage>[], hasMore: false),
            ),
          ),
        ],
        child: const MaterialApp(home: Scaffold(body: VoiceChatScreen())),
      ),
    );
    await tester.pumpAndSettle();
    expect(find.text('Chưa có cuộc trò chuyện nào'), findsOneWidget);

    ws.emit({
      'type': 'voice_transcript',
      'device_id': 'deskbot-02',
      'message': {
        'id': 'foreign_1',
        'device_id': 'deskbot-02',
        'session_id': 'sess_0002',
        'role': 'user',
        'text': 'Tin nhắn lạ không được hiện',
        'created_at': nowMs,
      },
    });
    await tester.pump();
    expect(find.text('Tin nhắn lạ không được hiện'), findsNothing);

    final liveEv = {
      'type': 'voice_transcript',
      'device_id': 'deskbot-01',
      'message': {
        'id': 'live_1_user',
        'device_id': 'deskbot-01',
        'session_id': 'sess_0003',
        'role': 'user',
        'text': 'Bật đèn bàn giúp mình',
        'created_at': nowMs,
      },
    };
    ws.emit(liveEv);
    ws.emit(liveEv); // Duplicate ID must not render twice
    await tester.pumpAndSettle();
    expect(find.text('Bật đèn bàn giúp mình'), findsOneWidget);
  });

  testWidgets('clear history dialog deletes messages and responds to WS clear',
      (tester) async {
    FlutterSecureStorage.setMockInitialValues({});
    final ws = _FakeWsClient();
    addTearDown(ws.dispose);
    var cleared = false;

    await tester.pumpWidget(
      ProviderScope(
        overrides: [
          wsClientProvider.overrideWithValue(ws),
          deviceControllerProvider
              .overrideWith((ref) => _FakeDeviceController(ref)),
          voiceChatControllerProvider.overrideWith(
            (ref) => VoiceChatController(
              deviceId: 'deskbot-01',
              ws: ws,
              fetcher: (id, {int limit = 60, int? before}) async => (
                messages: [
                  VoiceTranscriptMessage(
                    id: 'm1',
                    deviceId: 'deskbot-01',
                    sessionId: 'sess_1',
                    role: 'user',
                    text: 'Câu cần xóa',
                    createdAtMs: DateTime.now().millisecondsSinceEpoch,
                  ),
                ],
                hasMore: false,
              ),
              clearer: (id) async {
                expect(id, 'deskbot-01');
                cleared = true;
              },
            ),
          ),
        ],
        child: const MaterialApp(home: Scaffold(body: VoiceChatScreen())),
      ),
    );
    await tester.pumpAndSettle();
    expect(find.text('Câu cần xóa'), findsOneWidget);

    await tester.tap(find.byTooltip('Xóa lịch sử thoại'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Xóa'));
    await tester.pumpAndSettle();

    expect(cleared, isTrue);
    expect(find.text('Câu cần xóa'), findsNothing);
    expect(find.text('Chưa có cuộc trò chuyện nào'), findsOneWidget);
  });
}
