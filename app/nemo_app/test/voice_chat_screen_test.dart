import 'dart:async';

import 'package:flutter/cupertino.dart';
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
  final _stateCtrl = StreamController<WsConnectionState>.broadcast(sync: true);

  @override
  Stream<Map<String, dynamic>> get events => _ctrl.stream;

  @override
  Stream<WsConnectionState> get connectionStates => _stateCtrl.stream;

  void emit(Map<String, dynamic> ev) => _ctrl.add(ev);
  void emitState(WsConnectionState s) => _stateCtrl.add(s);

  @override
  Future<void> dispose() async {
    await _ctrl.close();
    await _stateCtrl.close();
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
    expect(find.text('Trực tuyến'), findsOneWidget);
    expect(find.text('Đang đồng bộ trực tiếp'), findsNothing);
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

    await tester.tap(find.byTooltip('Tùy chọn hội thoại'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Xóa lịch sử thoại'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Xóa'));
    await tester.pumpAndSettle();

    expect(cleared, isTrue);
    expect(find.text('Câu cần xóa'), findsNothing);
    expect(find.text('Chưa có cuộc trò chuyện nào'), findsOneWidget);
  });

  testWidgets(
      'sends text message with optimistic bubble, typing indicator, and deduplicates WS reply',
      (tester) async {
    FlutterSecureStorage.setMockInitialValues({});
    final ws = _FakeWsClient();
    addTearDown(ws.dispose);
    final sendCompleter = Completer<
        ({
          VoiceTranscriptMessage userMessage,
          VoiceTranscriptMessage assistantMessage,
          bool shownOnRobot,
        })>();
    String? sentText;
    bool? sentShowOnRobot;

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
              sender: (id, text,
                  {required String clientMsgId, required bool showOnRobot}) {
                sentText = text;
                sentShowOnRobot = showOnRobot;
                return sendCompleter.future;
              },
            ),
          ),
        ],
        child: const MaterialApp(home: Scaffold(body: VoiceChatScreen())),
      ),
    );
    await tester.pumpAndSettle();

    // Desktop/TV icon removed from default composer; option preserved inside overflow menu.
    expect(find.byIcon(CupertinoIcons.tv), findsNothing);
    expect(find.byIcon(CupertinoIcons.tv_fill), findsNothing);
    await tester.tap(find.byTooltip('Tùy chọn hội thoại'));
    await tester.pumpAndSettle();
    await tester.tap(find.text('Hiện trên màn hình Nemo'));
    await tester.pumpAndSettle();
    await tester.enterText(find.byType(TextField), 'Chào Nemo nhé');
    await tester.pump();
    await tester.tap(find.bySemanticsLabel('Gửi tin nhắn'));
    await tester.pump();

    expect(sentText, 'Chào Nemo nhé');
    expect(sentShowOnRobot, isTrue);
    expect(find.text('Chào Nemo nhé'), findsOneWidget);
    expect(find.byKey(const Key('nemo_typing_indicator')), findsOneWidget);

    final nowMs = DateTime.now().millisecondsSinceEpoch;
    final reply = VoiceTranscriptMessage(
      id: 'chat_reply_1',
      deviceId: 'deskbot-01',
      sessionId: 'chat_2026-12-23',
      role: 'assistant',
      text: 'Chào bạn! Hôm nay mình có thể giúp gì?',
      createdAtMs: nowMs + 50,
    );
    // Simulate simultaneous live WS push before HTTP resolves.
    ws.emit({
      'type': 'voice_transcript',
      'device_id': 'deskbot-01',
      'message': {
        'id': reply.id,
        'device_id': reply.deviceId,
        'session_id': reply.sessionId,
        'role': reply.role,
        'text': reply.text,
        'created_at': reply.createdAtMs,
      },
    });
    sendCompleter.complete((
      userMessage: VoiceTranscriptMessage(
        id: 'chat_user_1',
        deviceId: 'deskbot-01',
        sessionId: 'chat_2026-12-23',
        role: 'user',
        text: 'Chào Nemo nhé',
        createdAtMs: nowMs,
      ),
      assistantMessage: reply,
      shownOnRobot: true,
    ));
    await tester.pumpAndSettle();

    expect(find.byKey(const Key('nemo_typing_indicator')), findsNothing);
    expect(find.text('Chào bạn! Hôm nay mình có thể giúp gì?'), findsOneWidget);
  });

  testWidgets('restores draft text and removes optimistic bubble when send fails',
      (tester) async {
    FlutterSecureStorage.setMockInitialValues({});
    final ws = _FakeWsClient();
    addTearDown(ws.dispose);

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
              sender: (id, text,
                  {required String clientMsgId, required bool showOnRobot}) async {
                throw StateError('network down');
              },
            ),
          ),
        ],
        child: const MaterialApp(home: Scaffold(body: VoiceChatScreen())),
      ),
    );
    await tester.pumpAndSettle();

    await tester.enterText(find.byType(TextField), 'Tin nhắn lỗi');
    await tester.pump();
    await tester.tap(find.bySemanticsLabel('Gửi tin nhắn'));
    await tester.pumpAndSettle();

    expect(
      find.descendant(
        of: find.byType(SnackBar),
        matching:
            find.text('Chưa gửi được tin nhắn tới Nemo. Vui lòng thử lại.'),
      ),
      findsOneWidget,
    );
    expect(find.text('Chưa có cuộc trò chuyện nào'), findsOneWidget);
    final field = tester.widget<TextField>(find.byType(TextField));
    expect(field.controller?.text, 'Tin nhắn lỗi');
  });

  testWidgets('streams partial transcript in place and ignores stale partial after final',
      (tester) async {
    FlutterSecureStorage.setMockInitialValues({});
    final ws = _FakeWsClient();
    addTearDown(ws.dispose);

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

    ws.emit({
      'type': 'voice_transcript',
      'device_id': 'deskbot-01',
      'message': {
        'id': 's1_1_assistant',
        'device_id': 'deskbot-01',
        'session_id': 's1',
        'role': 'assistant',
        'text': 'Xin chào',
        'partial': true,
        'created_at': 1000,
      },
    });
    await tester.pumpAndSettle();
    expect(find.text('Xin chào ▍'), findsOneWidget);
    expect(find.text('Đang nói…'), findsOneWidget);

    ws.emit({
      'type': 'voice_transcript',
      'device_id': 'deskbot-01',
      'message': {
        'id': 's1_1_assistant',
        'device_id': 'deskbot-01',
        'session_id': 's1',
        'role': 'assistant',
        'text': 'Xin chào Minh Tâm!',
        'partial': false,
        'created_at': 1000,
      },
    });
    await tester.pumpAndSettle();
    expect(find.text('Xin chào Minh Tâm!'), findsOneWidget);
    expect(find.text('Đang nói…'), findsNothing);

    // Late out-of-order partial must not revert finalized text.
    ws.emit({
      'type': 'voice_transcript',
      'device_id': 'deskbot-01',
      'message': {
        'id': 's1_1_assistant',
        'device_id': 'deskbot-01',
        'session_id': 's1',
        'role': 'assistant',
        'text': 'Xin chào',
        'partial': true,
        'created_at': 1000,
      },
    });
    await tester.pump();
    expect(find.text('Xin chào Minh Tâm!'), findsOneWidget);
    expect(find.text('Đang nói…'), findsNothing);
  });

  testWidgets('auto-finalizes stale partial transcript as interrupted when terminal event is lost',
      (tester) async {
    FlutterSecureStorage.setMockInitialValues({});
    final ws = _FakeWsClient();
    addTearDown(ws.dispose);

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
              partialStaleTimeout: const Duration(milliseconds: 250),
              fetcher: (id, {int limit = 60, int? before}) async =>
                  (messages: const <VoiceTranscriptMessage>[], hasMore: false),
            ),
          ),
        ],
        child: const MaterialApp(home: Scaffold(body: VoiceChatScreen())),
      ),
    );
    await tester.pumpAndSettle();

    ws.emit({
      'type': 'voice_transcript',
      'device_id': 'deskbot-01',
      'message': {
        'id': 's_stall_1_assistant',
        'device_id': 'deskbot-01',
        'session_id': 's_stall',
        'role': 'assistant',
        'text': 'Đang nói dở',
        'partial': true,
        'created_at': 2000,
      },
    });
    await tester.pump();
    expect(find.text('Đang nói…'), findsOneWidget);

    await tester.pump(const Duration(milliseconds: 350));
    await tester.pumpAndSettle();
    expect(find.text('Đang nói…'), findsNothing);
    expect(find.text('Đã ngắt lời'), findsOneWidget);
    expect(find.text('Đang nói dở'), findsOneWidget);
  });

  testWidgets('reconciles stale partial transcript from server on WS reconnect',
      (tester) async {
    FlutterSecureStorage.setMockInitialValues({});
    final ws = _FakeWsClient();
    addTearDown(ws.dispose);
    var fetchCount = 0;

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
              partialStaleTimeout: const Duration(seconds: 30),
              fetcher: (id, {int limit = 60, int? before}) async {
                fetchCount++;
                if (fetchCount == 1) {
                  return (
                    messages: const <VoiceTranscriptMessage>[],
                    hasMore: false,
                  );
                }
                return (
                  messages: const <VoiceTranscriptMessage>[
                    VoiceTranscriptMessage(
                      id: 's_rc_1_assistant',
                      deviceId: 'deskbot-01',
                      sessionId: 's_rc',
                      role: 'assistant',
                      text: 'Câu hoàn chỉnh từ máy chủ',
                      partial: false,
                      interrupted: false,
                      createdAtMs: 3000,
                    ),
                  ],
                  hasMore: false,
                );
              },
            ),
          ),
        ],
        child: const MaterialApp(home: Scaffold(body: VoiceChatScreen())),
      ),
    );
    await tester.pumpAndSettle();

    ws.emit({
      'type': 'voice_transcript',
      'device_id': 'deskbot-01',
      'message': {
        'id': 's_rc_1_assistant',
        'device_id': 'deskbot-01',
        'session_id': 's_rc',
        'role': 'assistant',
        'text': 'Câu',
        'partial': true,
        'created_at': 3000,
      },
    });
    await tester.pump();
    expect(find.text('Đang nói…'), findsOneWidget);

    ws.emitState(WsConnectionState.disconnected);
    ws.emitState(WsConnectionState.connected);
    await tester.pumpAndSettle();
    expect(find.text('Đang nói…'), findsNothing);
    expect(find.text('Câu hoàn chỉnh từ máy chủ'), findsOneWidget);
  });

  testWidgets(
      'deduplicates concurrent final WS event and reconnect fetch with interrupted state',
      (tester) async {
    FlutterSecureStorage.setMockInitialValues({});
    final ws = _FakeWsClient();
    addTearDown(ws.dispose);
    var fetchCount = 0;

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
              partialStaleTimeout: const Duration(seconds: 30),
              fetcher: (id, {int limit = 60, int? before}) async {
                fetchCount++;
                if (fetchCount == 1) {
                  return (
                    messages: const <VoiceTranscriptMessage>[],
                    hasMore: false,
                  );
                }
                return (
                  messages: const <VoiceTranscriptMessage>[
                    VoiceTranscriptMessage(
                      id: 's_dup_1_assistant',
                      deviceId: 'deskbot-01',
                      sessionId: 's_dup',
                      role: 'assistant',
                      text: 'Câu bị ngắt kết nối',
                      partial: false,
                      interrupted: true,
                      createdAtMs: 4000,
                    ),
                  ],
                  hasMore: false,
                );
              },
            ),
          ),
        ],
        child: const MaterialApp(home: Scaffold(body: VoiceChatScreen())),
      ),
    );
    await tester.pumpAndSettle();

    ws.emit({
      'type': 'voice_transcript',
      'device_id': 'deskbot-01',
      'message': {
        'id': 's_dup_1_assistant',
        'device_id': 'deskbot-01',
        'session_id': 's_dup',
        'role': 'assistant',
        'text': 'Câu bị',
        'partial': true,
        'created_at': 4000,
      },
    });
    await tester.pump();
    expect(find.text('Đang nói…'), findsOneWidget);

    // Concurrent reconnect + duplicate final WS frame must result in a single interrupted bubble.
    ws.emitState(WsConnectionState.disconnected);
    ws.emitState(WsConnectionState.connected);
    ws.emit({
      'type': 'voice_transcript',
      'device_id': 'deskbot-01',
      'message': {
        'id': 's_dup_1_assistant',
        'device_id': 'deskbot-01',
        'session_id': 's_dup',
        'role': 'assistant',
        'text': 'Câu bị ngắt kết nối',
        'partial': false,
        'interrupted': true,
        'created_at': 4000,
      },
    });
    await tester.pumpAndSettle();
    expect(find.text('Đang nói…'), findsNothing);
    expect(find.text('Câu bị ngắt kết nối'), findsOneWidget);
    expect(find.text('Đã ngắt lời'), findsOneWidget);
  });
}
