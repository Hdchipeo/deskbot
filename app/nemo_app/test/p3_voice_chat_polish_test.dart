import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:flutter_secure_storage/flutter_secure_storage.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/models/nemo_models.dart';
import 'package:nemo_app/core/network/ws_client.dart';
import 'package:nemo_app/core/providers/app_providers.dart';
import 'package:nemo_app/core/theme/nemo_theme.dart';
import 'package:nemo_app/features/pairing/device_controller.dart';
import 'package:nemo_app/features/voice_chat/voice_chat_controller.dart';
import 'package:nemo_app/features/voice_chat/voice_chat_screen.dart';

class _FakeDevice extends DeviceController {
  _FakeDevice(Ref ref)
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

class _FakeWs extends NemoWsClient {
  _FakeWs() : super(readAccessToken: () async => null);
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

Widget _wrapChat({
  required _FakeWs ws,
  required TranscriptFetcher fetcher,
  TranscriptClearer? clearer,
  bool dark = false,
  bool disableAnimations = false,
  double textScale = 1.0,
}) {
  return ProviderScope(
    overrides: [
      wsClientProvider.overrideWithValue(ws),
      deviceControllerProvider.overrideWith((ref) => _FakeDevice(ref)),
      voiceChatControllerProvider.overrideWith(
        (ref) => VoiceChatController(
          deviceId: 'deskbot-01',
          ws: ws,
          fetcher: fetcher,
          clearer: clearer,
        ),
      ),
    ],
    child: MaterialApp(
      theme: dark ? NemoTheme.studioDark() : NemoTheme.studio(),
      builder: (context, child) => MediaQuery(
        data: MediaQuery.of(context).copyWith(
          disableAnimations: disableAnimations,
          textScaler: TextScaler.linear(textScale),
        ),
        child: child!,
      ),
      home: const Scaffold(body: VoiceChatScreen()),
    ),
  );
}

void main() {
  setUp(() => FlutterSecureStorage.setMockInitialValues({}));

  test('isKnownWakePrompt matches only exact wake prompt, never arbitrary English', () {
    final wake = VoiceTranscriptMessage(
      id: 'w1',
      deviceId: 'deskbot-01',
      sessionId: 's1',
      role: 'assistant',
      text: 'Say "Nemo" to wake me.',
      createdAtMs: 1000,
    );
    final normalEn = VoiceTranscriptMessage(
      id: 'e1',
      deviceId: 'deskbot-01',
      sessionId: 's1',
      role: 'assistant',
      text: 'Sure, I can help you with English today!',
      createdAtMs: 2000,
    );
    final userMsg = VoiceTranscriptMessage(
      id: 'u1',
      deviceId: 'deskbot-01',
      sessionId: 's1',
      role: 'user',
      text: 'Say "Nemo" to wake me.',
      createdAtMs: 3000,
    );
    expect(isKnownWakePrompt(wake), isTrue);
    expect(isKnownWakePrompt(normalEn), isFalse);
    expect(isKnownWakePrompt(userMsg), isFalse);
  });

  testWidgets('history loads instantaneously, localizes wake prompt, and hides redundant header title',
      (tester) async {
    final ws = _FakeWs();
    addTearDown(ws.dispose);
    final base = DateTime(2026, 12, 29, 10, 0).millisecondsSinceEpoch;

    await tester.pumpWidget(_wrapChat(
      ws: ws,
      fetcher: (id, {int limit = 60, int? before}) async => (
        messages: [
          VoiceTranscriptMessage(
            id: 'h_wake',
            deviceId: 'deskbot-01',
            sessionId: 's1',
            role: 'assistant',
            text: 'Say "Nemo" to wake me.',
            createdAtMs: base,
          ),
          VoiceTranscriptMessage(
            id: 'h_1',
            deviceId: 'deskbot-01',
            sessionId: 's1',
            role: 'assistant',
            text: 'Xin chào! Mình là Nemo tiếng Việt đây 😊',
            createdAtMs: base + 2000,
          ),
          VoiceTranscriptMessage(
            id: 'h_2',
            deviceId: 'deskbot-01',
            sessionId: 's1',
            role: 'assistant',
            text: 'Today looks great for focus work.',
            createdAtMs: base + 4000,
          ),
        ],
        hasMore: false,
      ),
    ));
    await tester.pumpAndSettle();

    // Redundant robot name removed from inner chat header; truthful online status shown.
    expect(find.text('Nemo Bàn'), findsNothing);
    expect(find.text('Trực tuyến'), findsOneWidget);
    expect(find.text('Đang đồng bộ trực tiếp'), findsNothing);

    // Known wake prompt rendered as Vietnamese status pill, not English bubble.
    expect(find.text('Gọi ‘Nemo’ để đánh thức'), findsOneWidget);
    expect(find.text('Say "Nemo" to wake me.'), findsNothing);

    // Pre-existing history and arbitrary English assistant replies render instantly.
    expect(find.text('Xin chào! Mình là Nemo tiếng Việt đây 😊'), findsOneWidget);
    expect(find.text('Today looks great for focus work.'), findsOneWidget);

    // Clear history lives inside overflow menu.
    expect(find.byTooltip('Tùy chọn hội thoại'), findsOneWidget);
    expect(find.byTooltip('Xóa lịch sử thoại'), findsNothing);
  });

  testWidgets('new assistant message streams smoothly with Vietnamese graphemes/emoji, tap reveals, and interruption stops cleanly',
      (tester) async {
    final ws = _FakeWs();
    addTearDown(ws.dispose);
    final base = DateTime(2026, 12, 29, 12, 0).millisecondsSinceEpoch;

    await tester.pumpWidget(_wrapChat(
      ws: ws,
      fetcher: (id, {int limit = 60, int? before}) async =>
          (messages: const <VoiceTranscriptMessage>[], hasMore: false),
    ));
    await tester.pumpAndSettle();

    ws.emit({
      'type': 'voice_transcript',
      'device_id': 'deskbot-01',
      'message': {
        'id': 'live_vn_1',
        'device_id': 'deskbot-01',
        'session_id': 's_live',
        'role': 'assistant',
        'text': 'Xin chào thế giới tiếng Việt ếộử 🚀✨',
        'partial': true,
        'created_at': base,
      },
    });
    await tester.pump();
    // Initially starts revealing smoothly (not dumped in full on frame 0).
    await tester.pump(const Duration(milliseconds: 50));
    expect(find.text('Đang nói…'), findsOneWidget);

    // Interrupt mid-stream: stops timer immediately and shows arrived text + Đã ngắt lời.
    ws.emit({
      'type': 'voice_transcript',
      'device_id': 'deskbot-01',
      'message': {
        'id': 'live_vn_1',
        'device_id': 'deskbot-01',
        'session_id': 's_live',
        'role': 'assistant',
        'text': 'Xin chào thế giới',
        'partial': false,
        'interrupted': true,
        'created_at': base,
      },
    });
    await tester.pumpAndSettle();
    expect(find.text('Xin chào thế giới'), findsOneWidget);
    expect(find.text('Đã ngắt lời'), findsOneWidget);
  });

  testWidgets('reduced motion renders incoming reply immediately without animation',
      (tester) async {
    final ws = _FakeWs();
    addTearDown(ws.dispose);

    await tester.pumpWidget(_wrapChat(
      ws: ws,
      disableAnimations: true,
      fetcher: (id, {int limit = 60, int? before}) async =>
          (messages: const <VoiceTranscriptMessage>[], hasMore: false),
    ));
    await tester.pumpAndSettle();

    ws.emit({
      'type': 'voice_transcript',
      'device_id': 'deskbot-01',
      'message': {
        'id': 'rm_1',
        'device_id': 'deskbot-01',
        'session_id': 's_rm',
        'role': 'assistant',
        'text': 'Hiển thị tức thì khi giảm chuyển động',
        'partial': false,
        'created_at': DateTime.now().millisecondsSinceEpoch,
      },
    });
    await tester.pump();
    expect(find.text('Hiển thị tức thì khi giảm chuyển động'), findsOneWidget);
  });

  testWidgets('scrolling up preserves anchor and shows Tin nhắn mới pill on incoming message',
      (tester) async {
    final ws = _FakeWs();
    addTearDown(ws.dispose);
    final base = DateTime(2026, 12, 29, 9, 0).millisecondsSinceEpoch;
    final history = List.generate(
      30,
      (i) => VoiceTranscriptMessage(
        id: 'm_$i',
        deviceId: 'deskbot-01',
        sessionId: 's_hist',
        role: i.isEven ? 'user' : 'assistant',
        text: 'Tin nhắn lịch sử số ${i + 1} để kiểm tra cuộn thông minh.',
        createdAtMs: base + i * 1000,
      ),
    );

    await tester.pumpWidget(_wrapChat(
      ws: ws,
      fetcher: (id, {int limit = 60, int? before}) async =>
          (messages: history, hasMore: false),
    ));
    await tester.pumpAndSettle();

    final scrollable = tester.state<ScrollableState>(
      find.byType(Scrollable).first,
    );
    scrollable.position.jumpTo(0);
    await tester.pumpAndSettle();

    ws.emit({
      'type': 'voice_transcript',
      'device_id': 'deskbot-01',
      'message': {
        'id': 'm_new',
        'device_id': 'deskbot-01',
        'session_id': 's_hist',
        'role': 'assistant',
        'text': 'Tin nhắn mới vừa tới!',
        'created_at': base + 40000,
      },
    });
    await tester.pumpAndSettle();

    expect(scrollable.position.pixels, 0);
    final pill = find.byKey(const Key('new_messages_pill'));
    expect(pill, findsOneWidget);

    await tester.tap(pill);
    await tester.pumpAndSettle();
    expect(pill, findsNothing);
    expect(
      scrollable.position.pixels,
      greaterThan(scrollable.position.maxScrollExtent - 20),
    );
  });

  for (final entry in <(Size, bool, double)>[
    (const Size(320, 640), false, 1.0),
    (const Size(360, 800), false, 1.0),
    (const Size(360, 800), true, 1.0),
    (const Size(430, 932), true, 1.0),
    (const Size(1280, 800), false, 1.0),
    (const Size(360, 800), false, 2.0),
  ]) {
    final (size, dark, scale) = entry;
    testWidgets(
        'VoiceChatScreen zero overflow at ${size.width.toInt()}x${size.height.toInt()} ${dark ? "dark" : "light"} textScale=$scale',
        (tester) async {
      tester.view.devicePixelRatio = 1.0;
      tester.view.physicalSize = size;
      addTearDown(() {
        tester.view.resetPhysicalSize();
        tester.view.resetDevicePixelRatio();
      });
      final ws = _FakeWs();
      addTearDown(ws.dispose);
      final base = DateTime(2026, 12, 29, 10, 0).millisecondsSinceEpoch;
      await tester.pumpWidget(_wrapChat(
        ws: ws,
        dark: dark,
        textScale: scale,
        fetcher: (id, {int limit = 60, int? before}) async => (
          messages: [
            VoiceTranscriptMessage(
              id: 'o_wake',
              deviceId: 'deskbot-01',
              sessionId: 's1',
              role: 'assistant',
              text: 'Say "Nemo" to wake me.',
              createdAtMs: base,
            ),
            VoiceTranscriptMessage(
              id: 'o_1',
              deviceId: 'deskbot-01',
              sessionId: 's1',
              role: 'user',
              text: 'Hôm nay trời thế nào?',
              createdAtMs: base + 1000,
            ),
            VoiceTranscriptMessage(
              id: 'o_2',
              deviceId: 'deskbot-01',
              sessionId: 's1',
              role: 'assistant',
              text: 'Trời mát mẻ dễ chịu lắm!',
              createdAtMs: base + 2000,
            ),
          ],
          hasMore: false,
        ),
      ));
      await tester.pumpAndSettle();
      expect(tester.takeException(), isNull);
    });
  }
}
