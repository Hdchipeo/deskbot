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
}

class _FakeDevice extends DeviceController {
  _FakeDevice(Ref ref, {bool ready = true})
      : super(
          userId: 'owner-v12',
          api: ref.read(apiClientProvider),
          ws: ref.read(wsClientProvider),
          storage: TokenStorage(),
        ) {
    state = DeviceState(
      devices: [NemoDevice(deviceId: 'deskbot-01', name: 'Nemo', online: ready)],
      activeDeviceId: 'deskbot-01',
      ready: ready,
    );
  }
}

VoiceTranscriptMessage _msg({
  required String id,
  required String role,
  required String text,
  bool partial = false,
  List<String> replySuggestions = const [],
}) =>
    VoiceTranscriptMessage(
      id: id,
      deviceId: 'deskbot-01',
      sessionId: 's1',
      role: role,
      text: text,
      partial: partial,
      replySuggestions: replySuggestions,
      createdAtMs: 1700000000000,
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

  test('suppresses chips for open-ended, ambiguous, Vietnamese, offline, and stale turns', () {
    // Open-ended / ambiguous questions & plain statements => suppressed (no generic yes/no).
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
        reason: 'Should suppress chips for: $text',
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

    // Vietnamese mode => suppressed.
    expect(
      buildEnglishReplySuggestions(
        messages: [_msg(id: 'v1', role: 'assistant', text: 'Hôm nay bạn muốn luyện gì?')],
        sending: false,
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

  testWidgets('greetings-or-vocabulary chips fill editable draft, never auto-send, and clear on next turn',
      (tester) async {
    var sendCalls = 0;
    final ws = _FakeWs();
    addTearDown(ws.dispose);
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
          home: const Scaffold(
            body: VoiceChatScreen(enableEnglishReplySuggestions: true),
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

    // After sending and receiving an open-ended follow-up, all old choice chips are gone (no stale chips),
    // while the sent user message bubble remains in the transcript.
    await tester.tap(find.bySemanticsLabel('Gửi tin nhắn'));
    await tester.pumpAndSettle();
    expect(sendCalls, 1);
    expect(find.byKey(const Key('english_reply_chip_0')), findsNothing);
    expect(find.byKey(const Key('english_reply_chip_1')), findsNothing);
    expect(find.byKey(const Key('english_reply_chip_2')), findsNothing);
    expect(find.text('Let’s practice vocabulary.'), findsOneWidget);
  });

  testWidgets('default VoiceChatScreen hides chips when production flag defaults OFF',
      (tester) async {
    final ws = _FakeWs();
    addTearDown(ws.dispose);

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
