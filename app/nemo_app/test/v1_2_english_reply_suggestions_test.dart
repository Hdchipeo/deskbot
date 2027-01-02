import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/config/app_config.dart';
import 'package:nemo_app/core/models/nemo_models.dart';
import 'package:nemo_app/core/network/ws_client.dart';
import 'package:nemo_app/core/providers/app_providers.dart';
import 'package:nemo_app/core/storage/token_storage.dart';
import 'package:nemo_app/core/theme/nemo_theme.dart';
import 'package:nemo_app/features/pairing/device_controller.dart';
import 'package:nemo_app/features/voice_chat/english_reply_suggestions.dart';
import 'package:nemo_app/features/voice_chat/voice_chat_controller.dart';
import 'package:nemo_app/features/voice_chat/voice_chat_screen.dart';

class _FakeWs extends NemoWsClient {
  _FakeWs() : super(readAccessToken: () async => null);
  final stream = StreamController<Map<String, dynamic>>.broadcast(sync: true);
  final conn = StreamController<WsConnectionState>.broadcast(sync: true);

  @override
  Stream<Map<String, dynamic>> get events => stream.stream;

  @override
  Stream<WsConnectionState> get connectionStates => conn.stream;

  Future<void> closeAll() async {
    await stream.close();
    await conn.close();
    await dispose();
  }
}

class _FakeDevice extends DeviceController {
  _FakeDevice(Ref ref, {bool ready = true, String deviceId = 'deskbot-01', int epoch = 1})
      : super(
          userId: 'owner-v12',
          api: ref.read(apiClientProvider),
          ws: ref.read(wsClientProvider),
          storage: TokenStorage(),
        ) {
    setDevice(deviceId: deviceId, ready: ready, epoch: epoch);
  }

  void setDevice({required String deviceId, bool ready = true, int epoch = 1}) {
    state = DeviceState(
      devices: [
        NemoDevice(
          deviceId: deviceId,
          name: 'Nemo',
          online: ready,
          ownershipVersion: epoch,
        ),
      ],
      activeDeviceId: deviceId,
      ready: ready,
    );
  }
}

VoiceTranscriptMessage _msg({
  required String id,
  required String role,
  required String text,
  String deviceId = 'deskbot-01',
  String sessionId = 's1',
  bool partial = false,
  bool interrupted = false,
  List<String> replySuggestions = const [],
  int createdAtMs = 1700000000000,
}) =>
    VoiceTranscriptMessage(
      id: id,
      deviceId: deviceId,
      sessionId: sessionId,
      role: role,
      text: text,
      partial: partial,
      interrupted: interrupted,
      replySuggestions: replySuggestions,
      createdAtMs: createdAtMs,
    );

void main() {
  test('production default flag for v1.2 English Reply Suggestions is OFF', () {
    expect(AppConfig.englishReplySuggestionsEnabled, isFalse);
  });

  test('recognizes explicit A-or-B choice questions with direct choices + follow-up (no generic yes/no)', () {
    final chips = buildEnglishReplySuggestions(
      messages: [
        _msg(
          id: 'a1',
          role: 'assistant',
          text: 'Great! Would you like to practice English greetings or vocabulary today?',
        ),
      ],
      sending: false,
    );
    expect(chips, [
      'Let’s practice greetings.',
      'Let’s practice vocabulary.',
      'Which one is easier?',
    ]);
    expect(chips, isNot(contains('Yes, please!')));
    expect(chips, isNot(contains('Not right now.')));

    expect(
      buildEnglishReplySuggestions(
        messages: [
          _msg(id: 'a2', role: 'assistant', text: 'Do you prefer coffee or tea?'),
        ],
        sending: false,
      ),
      ['I prefer coffee.', 'I prefer tea.', 'Either is fine!'],
    );

    expect(
      buildEnglishReplySuggestions(
        messages: [
          _msg(
            id: 'a3',
            role: 'assistant',
            text: 'Should we start with listening or speaking first?',
          ),
        ],
        sending: false,
      ),
      [
        'Let’s start with listening.',
        'Let’s start with speaking.',
        'Which one is easier?',
      ],
    );

    expect(
      buildEnglishReplySuggestions(
        messages: [_msg(id: 'a4', role: 'assistant', text: 'Tea or coffee?')],
        sending: false,
      ),
      ['Tea, please.', 'Coffee, please.', 'Either is fine!'],
    );
  });

  test('suppresses chips for open-ended (non-practice), interrupted, session mismatch, Vietnamese, offline, and stale turns', () {
    for (final text in [
      'What did you do this weekend?',
      'Why do you like learning English?',
      'Which city would you visit?',
      'Today looks great for focus work.',
      'Can you pick a topic like travel, food, or music?',
    ]) {
      expect(
        buildEnglishReplySuggestions(
          messages: [_msg(id: 'o1', role: 'assistant', text: text)],
          sending: false,
        ),
        isEmpty,
        reason: 'Should suppress chips outside English Practice for: $text',
      );
    }

    // Structured provider suggestions win when valid and English.
    expect(
      buildEnglishReplySuggestions(
        messages: [
          _msg(
            id: 's1',
            role: 'assistant',
            text: 'What color do you like?',
            replySuggestions: const ['I like blue.', 'Green is nice.'],
          ),
        ],
        sending: false,
      ),
      ['I like blue.', 'Green is nice.'],
    );

    // Interrupted assistant turn => suppressed.
    expect(
      buildEnglishReplySuggestions(
        messages: [
          _msg(
            id: 'i1',
            role: 'assistant',
            text: 'Would you like to practice English greetings or vocabulary today?',
            interrupted: true,
          ),
        ],
        sending: false,
        englishPracticeMode: true,
      ),
      isEmpty,
    );

    // Session mismatch => suppressed.
    expect(
      buildEnglishReplySuggestions(
        messages: [
          _msg(
            id: 'sess1',
            role: 'assistant',
            sessionId: 'old_session',
            text: 'Are you ready?',
          ),
        ],
        sending: false,
        activeSessionId: 'new_session',
      ),
      isEmpty,
    );

    // Dismissed turn ID => suppressed.
    expect(
      buildEnglishReplySuggestions(
        messages: [_msg(id: 'd1', role: 'assistant', text: 'Are you ready?')],
        sending: false,
        dismissedTurnId: 'd1',
      ),
      isEmpty,
    );

    // Vietnamese mode => suppressed even if englishPracticeMode is true.
    expect(
      buildEnglishReplySuggestions(
        messages: [_msg(id: 'v1', role: 'assistant', text: 'Hôm nay bạn muốn luyện gì?')],
        sending: false,
        englishPracticeMode: true,
      ),
      isEmpty,
    );

    // Offline => suppressed.
    expect(
      buildEnglishReplySuggestions(
        messages: [
          _msg(
            id: 'a1',
            role: 'assistant',
            text: 'Would you like to practice English greetings or vocabulary today?',
          ),
        ],
        sending: false,
        online: false,
        englishPracticeMode: true,
      ),
      isEmpty,
    );

    // Stale turns (new user turn, sending, partial, wake prompt, disabled) => suppressed.
    expect(
      buildEnglishReplySuggestions(
        messages: [
          _msg(
            id: 'a1',
            role: 'assistant',
            text: 'Would you like to practice English greetings or vocabulary today?',
          ),
          _msg(id: 'u1', role: 'user', text: 'Let’s practice greetings.'),
        ],
        sending: false,
        englishPracticeMode: true,
      ),
      isEmpty,
    );
    expect(
      buildEnglishReplySuggestions(
        messages: [_msg(id: 'a1', role: 'assistant', text: 'Are you ready?')],
        sending: true,
      ),
      isEmpty,
    );
    expect(
      buildEnglishReplySuggestions(
        messages: [_msg(id: 'a1', role: 'assistant', text: 'Are you ready?', partial: true)],
        sending: false,
      ),
      isEmpty,
    );
    expect(
      buildEnglishReplySuggestions(
        messages: [_msg(id: 'w1', role: 'assistant', text: 'Say "Nemo" to wake me.')],
        sending: false,
      ),
      isEmpty,
    );
    expect(
      buildEnglishReplySuggestions(
        messages: [_msg(id: 'a1', role: 'assistant', text: 'Are you ready?')],
        sending: false,
        enabled: false,
      ),
      isEmpty,
    );
  });

  test('English Practice mode emits contextual non-fabricating beginner replies', () {
    final nameChips = buildEnglishReplySuggestions(
      messages: [_msg(id: 'p1', role: 'assistant', text: 'What is your name?')],
      sending: false,
      englishPracticeMode: true,
    );
    expect(nameChips, ['Nice to meet you!', 'My name is ...', 'Let’s practice introductions.']);
    expect(nameChips.join(' '), isNot(contains('Tam')));

    final originChips = buildEnglishReplySuggestions(
      messages: [_msg(id: 'p2', role: 'assistant', text: 'Where are you from?')],
      sending: false,
      englishPracticeMode: true,
    );
    expect(originChips, ['I am from ...', 'I live in ...', 'How about you?']);
    expect(originChips.join(' '), isNot(contains('Vietnam')));

    final weekendChips = buildEnglishReplySuggestions(
      messages: [_msg(id: 'p3', role: 'assistant', text: 'What did you do this weekend?')],
      sending: false,
      englishPracticeMode: true,
    );
    expect(weekendChips, ['It was relaxing.', 'I stayed home.', 'Ask me another question.']);

    final storyChips = buildEnglishReplySuggestions(
      messages: [_msg(id: 'p4', role: 'assistant', text: 'Once upon a time in a quiet garden.')],
      sending: false,
      englishPracticeMode: true,
    );
    expect(storyChips, ['What happened next?', 'Tell me more.', 'Let’s try another one.']);
  });

  test('VoiceChatController preserves replySuggestions on partial-to-final merge and clears on interruption', () async {
    final ws = _FakeWs();
    addTearDown(ws.closeAll);
    final ctrl = VoiceChatController(
      deviceId: 'deskbot-01',
      ws: ws,
      fetcher: (_, {int limit = 60, int? before}) async => (messages: const <VoiceTranscriptMessage>[], hasMore: false),
    );
    await ctrl.loadInitial();

    // 1. Partial arrives first => no suggestions.
    ws.stream.add({
      'type': 'voice_transcript',
      'device_id': 'deskbot-01',
      'message': {
        'id': 'turn_1',
        'device_id': 'deskbot-01',
        'session_id': 'sess_en_1',
        'role': 'assistant',
        'text': 'What color',
        'partial': true,
        'interrupted': false,
        'created_at': 1700000001000,
      },
    });
    expect(ctrl.state.messages.last.partial, isTrue);
    expect(ctrl.state.messages.last.replySuggestions, isEmpty);

    // 2. Final arrives with structured suggestions => preserved on merge.
    ws.stream.add({
      'type': 'voice_transcript',
      'device_id': 'deskbot-01',
      'message': {
        'id': 'turn_1',
        'device_id': 'deskbot-01',
        'session_id': 'sess_en_1',
        'role': 'assistant',
        'text': 'What color do you like?',
        'partial': false,
        'interrupted': false,
        'reply_suggestions': ['I like blue.', 'I prefer green.'],
        'created_at': 1700000001500,
      },
    });
    expect(ctrl.state.messages.last.partial, isFalse);
    expect(ctrl.state.messages.last.replySuggestions, ['I like blue.', 'I prefer green.']);

    // 3. Interrupted update clears suggestions.
    ws.stream.add({
      'type': 'voice_transcript',
      'device_id': 'deskbot-01',
      'message': {
        'id': 'turn_1',
        'device_id': 'deskbot-01',
        'session_id': 'sess_en_1',
        'role': 'assistant',
        'text': 'What color do you',
        'partial': false,
        'interrupted': true,
        'reply_suggestions': ['I like blue.'],
        'created_at': 1700000001600,
      },
    });
    expect(ctrl.state.messages.last.interrupted, isTrue);
    expect(ctrl.state.messages.last.replySuggestions, isEmpty);
    ctrl.dispose();
  });

  testWidgets('greetings-or-vocabulary chips fill editable draft, never auto-send, and clear on next turn',
      (tester) async {
    var sendCalls = 0;
    final ws = _FakeWs();
    addTearDown(ws.closeAll);
    final ctrl = VoiceChatController(
      deviceId: 'deskbot-01',
      ws: ws,
      fetcher: (_, {int limit = 60, int? before}) async => (
        messages: [
          _msg(
            id: 'a1',
            role: 'assistant',
            text: 'Great! Would you like to practice English greetings or vocabulary today?',
          ),
        ],
        hasMore: false,
      ),
      sender: (id, text, {required clientMsgId, required showOnRobot}) async {
        sendCalls++;
        return (
          userMessage: _msg(id: clientMsgId, role: 'user', text: text),
          assistantMessage: _msg(id: 'a2', role: 'assistant', text: 'What did you do today?'),
          shownOnRobot: false,
        );
      },
    );

    await tester.pumpWidget(
      ProviderScope(
        overrides: [
          wsClientProvider.overrideWithValue(ws),
          deviceControllerProvider.overrideWith((ref) => _FakeDevice(ref)),
          voiceChatControllerProvider.overrideWith((_) => ctrl),
        ],
        child: MaterialApp(
          theme: NemoTheme.studio(),
          home: Scaffold(
            body: VoiceChatScreen(
              enableEnglishReplySuggestions: true,
              voicePresetLoader: (_) async => 'vi_general',
            ),
          ),
        ),
      ),
    );
    await tester.pumpAndSettle();

    expect(find.text('Let’s practice greetings.'), findsOneWidget);
    expect(find.text('Let’s practice vocabulary.'), findsOneWidget);
    expect(find.text('Which one is easier?'), findsOneWidget);

    await tester.tap(find.byKey(const Key('english_reply_chip_1')));
    await tester.pump();
    final field = tester.widget<TextField>(find.byType(TextField));
    expect(field.controller?.text, 'Let’s practice vocabulary.');
    expect(sendCalls, 0);

    // User can edit the filled draft before sending.
    await tester.enterText(find.byType(TextField), 'Let’s practice vocabulary first.');
    await tester.pump();
    expect(sendCalls, 0);

    await tester.tap(find.bySemanticsLabel('Gửi tin nhắn'));
    await tester.pumpAndSettle();
    expect(sendCalls, 1);
    expect(find.byKey(const Key('english_reply_chip_0')), findsNothing);
    expect(find.byKey(const Key('english_reply_chip_1')), findsNothing);
    expect(find.byKey(const Key('english_reply_chip_2')), findsNothing);
    expect(find.text('Let’s practice vocabulary first.'), findsOneWidget);
  });

  testWidgets('preset change via WS voice_config_updated cancels active English Practice chips immediately',
      (tester) async {
    final ws = _FakeWs();
    addTearDown(ws.closeAll);
    var currentPreset = 'english_practice';
    final ctrl = VoiceChatController(
      deviceId: 'deskbot-01',
      ws: ws,
      fetcher: (_, {int limit = 60, int? before}) async => (
        messages: [
          _msg(
            id: 'ep1',
            role: 'assistant',
            text: 'What did you do this weekend?',
          ),
        ],
        hasMore: false,
      ),
    );

    await tester.pumpWidget(
      ProviderScope(
        overrides: [
          wsClientProvider.overrideWithValue(ws),
          deviceControllerProvider.overrideWith((ref) => _FakeDevice(ref)),
          voiceChatControllerProvider.overrideWith((_) => ctrl),
        ],
        child: MaterialApp(
          theme: NemoTheme.studio(),
          home: Scaffold(
            body: VoiceChatScreen(
              enableEnglishReplySuggestions: true,
              voicePresetLoader: (_) async => currentPreset,
            ),
          ),
        ),
      ),
    );
    await tester.pumpAndSettle();

    expect(find.text('It was relaxing.'), findsOneWidget);
    expect(find.byKey(const Key('english_reply_chip_0')), findsOneWidget);

    // Switching preset to vi_general via WS event immediately cancels chips.
    currentPreset = 'vi_general';
    ws.stream.add({'type': 'voice_config_updated', 'device_id': 'deskbot-01'});
    await tester.pumpAndSettle();

    expect(find.byKey(const Key('english_reply_chip_0')), findsNothing);
  });

  testWidgets('chips survive 360px Dark Mode at 200% text scaling without overflow and keep 48px tap targets',
      (tester) async {
    tester.view.devicePixelRatio = 1;
    tester.view.physicalSize = const Size(360, 760);
    addTearDown(tester.view.resetPhysicalSize);
    addTearDown(tester.view.resetDevicePixelRatio);

    final ws = _FakeWs();
    addTearDown(ws.closeAll);
    final ctrl = VoiceChatController(
      deviceId: 'deskbot-01',
      ws: ws,
      fetcher: (_, {int limit = 60, int? before}) async => (
        messages: [
          _msg(
            id: 'd1',
            role: 'assistant',
            text: 'Great! Would you like to practice English greetings or vocabulary today?',
          ),
        ],
        hasMore: false,
      ),
    );

    await tester.pumpWidget(
      ProviderScope(
        overrides: [
          wsClientProvider.overrideWithValue(ws),
          deviceControllerProvider.overrideWith((ref) => _FakeDevice(ref)),
          voiceChatControllerProvider.overrideWith((_) => ctrl),
        ],
        child: MaterialApp(
          theme: NemoTheme.studioDark(),
          builder: (context, child) => MediaQuery(
            data: MediaQuery.of(context).copyWith(
              textScaler: const TextScaler.linear(2.0),
              disableAnimations: true,
            ),
            child: child!,
          ),
          home: Scaffold(
            body: VoiceChatScreen(
              enableEnglishReplySuggestions: true,
              voicePresetLoader: (_) async => 'english_practice',
            ),
          ),
        ),
      ),
    );
    await tester.pumpAndSettle();

    final chip0 = find.byKey(const Key('english_reply_chip_0'));
    expect(chip0, findsOneWidget);
    expect(tester.getSize(chip0).height, greaterThanOrEqualTo(48));
    expect(tester.takeException(), isNull);
  });

  testWidgets('default VoiceChatScreen hides chips when production flag defaults OFF',
      (tester) async {
    final ws = _FakeWs();
    addTearDown(ws.closeAll);

    await tester.pumpWidget(
      ProviderScope(
        overrides: [
          wsClientProvider.overrideWithValue(ws),
          deviceControllerProvider.overrideWith((ref) => _FakeDevice(ref)),
          voiceChatControllerProvider.overrideWith(
            (_) => VoiceChatController(
              deviceId: 'deskbot-01',
              ws: ws,
              fetcher: (_, {int limit = 60, int? before}) async => (
                messages: [
                  _msg(
                    id: 'a1',
                    role: 'assistant',
                    text: 'Great! Would you like to practice English greetings or vocabulary today?',
                  ),
                ],
                hasMore: false,
              ),
            ),
          ),
        ],
        child: MaterialApp(
          theme: NemoTheme.studio(),
          home: const Scaffold(body: VoiceChatScreen()),
        ),
      ),
    );
    await tester.pumpAndSettle();

    expect(find.byKey(const Key('english_reply_chip_0')), findsNothing);
  });
}
