import '../../core/models/nemo_models.dart';
import 'voice_chat_screen.dart';

final RegExp _viDiacriticRe = RegExp(
  r'[àáảãạăằắẳẵặâầấẩẫậèéẻẽẹêềếểễệìíỉĩịòóỏõọôồốổỗộơờớởỡợùúủũụưừứửữựỳýỷỹỵđ]',
  caseSensitive: false,
);

final RegExp _viPlainWordRe = RegExp(
  r'\b(xin chao|chao ban|minh|ban|khong|co the|hom nay|cam on|giup gi|duoc)\b',
  caseSensitive: false,
);

final RegExp _asciiLetterRe = RegExp(r'[A-Za-z]{2,}');
final RegExp _whWordRe = RegExp(
  r'\b(what|which|why|where|when|who|whom|whose|how)\b',
  caseSensitive: false,
);
final RegExp _trailingFillerRe = RegExp(
  r'\s+\b(today|now|first|please|together|tonight|tomorrow|right now)\b$',
  caseSensitive: false,
);
final RegExp _prefixNoiseRe = RegExp(
  r'^(english|a|an|the|some|about|on|for|with|in|to)\s+',
  caseSensitive: false,
);

/// Returns true when [text] looks like Vietnamese conversation.
bool looksVietnameseText(String text) =>
    _viDiacriticRe.hasMatch(text) || _viPlainWordRe.hasMatch(text);

String _cleanChoice(String raw, {bool stripLeadingContext = true}) {
  var s = raw.trim().replaceAll(RegExp(r'[?.!,;:"]+$'), '').trim();
  while (_trailingFillerRe.hasMatch(s)) {
    s = s.replaceFirst(_trailingFillerRe, '').trim();
  }
  if (stripLeadingContext) {
    while (_prefixNoiseRe.hasMatch(s)) {
      s = s.replaceFirst(_prefixNoiseRe, '').trim();
    }
  }
  // Keep chips compact and beginner-friendly (max 4 short words).
  final words = s.split(RegExp(r'\s+')).where((w) => w.isNotEmpty).toList();
  if (words.isEmpty || words.length > 4) return '';
  return words.join(' ');
}

String _capitalize(String s) =>
    s.isEmpty ? s : '${s[0].toUpperCase()}${s.substring(1)}';

/// Extracts the last explicit question sentence from [text], or empty string.
String _lastQuestionSentence(String text) {
  final parts = text.split(RegExp(r'(?<=[.!?])\s+'));
  for (var i = parts.length - 1; i >= 0; i--) {
    final p = parts[i].trim();
    if (p.endsWith('?')) return p;
  }
  return '';
}

/// Attempts to parse an explicit A-or-B choice question and returns 3 direct,
/// beginner-friendly reply drafts (choice A, choice B, plus one natural follow-up).
/// Returns `null` when no clean binary choice can be inferred reliably.
List<String>? _extractABChoice(String question) {
  final q = question.trim();
  if (!q.endsWith('?')) return null;
  final body = q.substring(0, q.length - 1).trim();
  final lower = body.toLowerCase();

  // Reject "or not" yes/no tails and multi-way ambiguity with multiple "or"s.
  if (RegExp(r'\bor not\b').hasMatch(lower)) return null;
  if (RegExp(r'\bor\b').allMatches(lower).length != 1) return null;

  // Pattern 1: "Would you like to <verb> <A> or <B>?" / "Should we <verb> <A> or <B>?" / "Do you want to <verb> <A> or <B>?"
  final actionMatch = RegExp(
    r'(?:would you like to|do you want to|shall we|should we|can we|want to)\s+([a-z]+(?:\s+with)?)\s+(.+?)\s+or\s+(.+)$',
    caseSensitive: false,
  ).firstMatch(body);
  if (actionMatch != null) {
    final verb = actionMatch.group(1)!.trim().toLowerCase();
    final a = _cleanChoice(actionMatch.group(2)!);
    final b = _cleanChoice(actionMatch.group(3)!);
    if (a.isNotEmpty && b.isNotEmpty && a.toLowerCase() != b.toLowerCase()) {
      return [
        'Let’s $verb $a.',
        'Let’s $verb $b.',
        'Which one is easier?',
      ];
    }
  }

  // Pattern 2: "Do you prefer/like <A> or <B>?" / "Would you prefer <A> or <B>?"
  final preferMatch = RegExp(
    r'(?:do you|would you)\s+(prefer|like)\s+(.+?)\s+or\s+(.+)$',
    caseSensitive: false,
  ).firstMatch(body);
  if (preferMatch != null) {
    final verb = preferMatch.group(1)!.trim().toLowerCase();
    final a = _cleanChoice(preferMatch.group(2)!);
    final b = _cleanChoice(preferMatch.group(3)!);
    if (a.isNotEmpty && b.isNotEmpty && a.toLowerCase() != b.toLowerCase()) {
      return [
        'I $verb $a.',
        'I $verb $b.',
        'Either is fine!',
      ];
    }
  }

  // Pattern 3: Short bare choice question like "Tea or coffee?" / "Morning or evening?"
  final bareMatch = RegExp(
    r'^([A-Za-z][A-Za-z\s]{0,24}?)\s+or\s+([A-Za-z][A-Za-z\s]{0,24})$',
  ).firstMatch(body);
  if (bareMatch != null && !_whWordRe.hasMatch(lower)) {
    final a = _cleanChoice(bareMatch.group(1)!, stripLeadingContext: false);
    final b = _cleanChoice(bareMatch.group(2)!, stripLeadingContext: false);
    if (a.isNotEmpty &&
        b.isNotEmpty &&
        a.toLowerCase() != b.toLowerCase() &&
        !RegExp(r'\b(do|are|is|can|will|should|would)\b', caseSensitive: false)
            .hasMatch(a)) {
      return [
        '${_capitalize(a)}, please.',
        '${_capitalize(b)}, please.',
        'Either is fine!',
      ];
    }
  }

  return null;
}

/// Builds 2–3 short, context-aware, beginner-friendly English reply chips
/// above the composer strictly during active English-learning conversations.
///
/// Safety & UX guarantees:
/// - Returns `[]` when disabled, offline, sending, partial, interrupted, empty,
///   user's turn, wake prompt, dismissed turn, or mismatched session.
/// - Returns `[]` in Vietnamese mode.
/// - Prefers sanitized structured `reply_suggestions` from backend/provider when present.
/// - Recognizes explicit A-or-B choice questions with direct answers + one natural follow-up.
/// - Provides non-fabricating beginner replies during active English Practice mode.
/// - Never emits generic yes/no replies to choice (`or`) or open-ended (`what/why/how/...`) questions.
/// - Suppresses chips whenever intent cannot be inferred reliably outside English Practice.
/// - Zero fabricated personal facts and zero extra blocking network calls.
List<String> buildEnglishReplySuggestions({
  required List<VoiceTranscriptMessage> messages,
  required bool sending,
  bool enabled = true,
  bool online = true,
  bool englishPracticeMode = false,
  String? activeSessionId,
  String? dismissedTurnId,
}) {
  if (!enabled || !online || sending || messages.isEmpty) return const [];
  final last = messages.last;
  if (last.isUser ||
      last.partial ||
      last.interrupted ||
      isKnownWakePrompt(last)) {
    return const [];
  }
  if (dismissedTurnId != null &&
      dismissedTurnId.isNotEmpty &&
      last.id == dismissedTurnId) {
    return const [];
  }
  if (activeSessionId != null &&
      activeSessionId.isNotEmpty &&
      last.sessionId.isNotEmpty &&
      last.sessionId != activeSessionId) {
    return const [];
  }
  final text = last.text.trim();
  if (text.isEmpty || looksVietnameseText(text) || !_asciiLetterRe.hasMatch(text)) {
    return const [];
  }

  // 1. Prefer structured provider suggestions when available.
  final structured = last.replySuggestions
      .map((s) => s.trim())
      .where((s) => s.isNotEmpty && s.length <= 48 && !looksVietnameseText(s))
      .toSet()
      .take(3)
      .toList(growable: false);
  if (structured.length >= 2) {
    return structured;
  }

  const practiceSupport = [
    'Could you repeat that?',
    'Can you give me an example?',
    'Please speak a bit slower.',
  ];
  final question = _lastQuestionSentence(text);
  final lower = text.toLowerCase();

  // 2. Explicit A-or-B choice questions (checked strictly BEFORE yes/no).
  if (question.isNotEmpty) {
    final choiceChips = _extractABChoice(question);
    if (choiceChips != null) return choiceChips;

    final qLower = question.toLowerCase();

    // Never offer generic yes/no to any remaining "or" choice question.
    if (RegExp(r'\bor\b').hasMatch(qLower) && !RegExp(r'\bor not\b').hasMatch(qLower)) {
      return englishPracticeMode ? practiceSupport : const [];
    }
    if (RegExp(r'\b(how are you|how is your day|how’s your day|how\x27s your day)\b')
        .hasMatch(qLower)) {
      return const [
        'I am good, thank you!',
        'Not bad. How about you?',
        'Let’s practice English.',
      ];
    }

    // Contextual beginner-friendly English Practice prompts (never fabricate personal facts).
    if (englishPracticeMode) {
      if (RegExp(r'\b(what.*name|who are you|introduce yourself)\b').hasMatch(qLower)) {
        return const [
          'Nice to meet you!',
          'My name is ...',
          'Let’s practice introductions.',
        ];
      }
      if (RegExp(r'\b(where.*from|where.*live)\b').hasMatch(qLower)) {
        return const [
          'I am from ...',
          'I live in ...',
          'How about you?',
        ];
      }
      if (RegExp(r'\b(weekend|yesterday|today)\b').hasMatch(qLower)) {
        return const [
          'It was relaxing.',
          'I stayed home.',
          'Ask me another question.',
        ];
      }
      if (RegExp(r'\b(hobbies|free time|like doing|favorite)\b').hasMatch(qLower)) {
        return const [
          'I like reading.',
          'I enjoy music.',
          'What about you?',
        ];
      }
      if (RegExp(r'\b(food|eat|drink|breakfast|lunch|dinner)\b').hasMatch(qLower)) {
        return const [
          'I like simple food.',
          'What do you recommend?',
          'Let’s talk about drinks.',
        ];
      }
      if (RegExp(r'\b(travel|weather|work|study|job|school)\b').hasMatch(qLower)) {
        return const [
          'Tell me more about it.',
          'Can you give me an example?',
          'Please ask a simpler question.',
        ];
      }
    }

    if (_whWordRe.hasMatch(qLower)) {
      return englishPracticeMode ? practiceSupport : const [];
    }

    // 3. Explicit beginner yes/no readiness or confirmation question.
    if (RegExp(r'^(do|did|does|can|could|would|should|are|is|will|shall)\b')
            .hasMatch(qLower) ||
        RegExp(r'\b(are you ready|would you like|do you want|shall we|can we|want to try)\b')
            .hasMatch(qLower)) {
      return const [
        'Yes, please!',
        'Not right now.',
        'Can you say it slowly?',
      ];
    }

    return englishPracticeMode ? practiceSupport : const [];
  }

  // 4. Greeting / check-in statement without a question mark.
  if (RegExp(r'\b(good morning|good afternoon|good evening|nice to meet you)\b')
      .hasMatch(lower)) {
    return const [
      'Nice to meet you!',
      'Let’s practice English.',
      'Ask me a simple question.',
    ];
  }

  // 5. Explicit pronunciation / repeat / practice prompt.
  if (RegExp(r'\b(repeat after me|try saying|practice saying|pronounce)\b')
      .hasMatch(lower)) {
    return const [
      'Say it slowly, please.',
      'Can you give an example?',
      'Let me try again.',
    ];
  }

  // 6. Active English Practice continuation or learner support.
  if (englishPracticeMode) {
    if (RegExp(r'\b(story|once upon|garden|great job|well done|keep going)\b')
        .hasMatch(lower)) {
      return const [
        'What happened next?',
        'Tell me more.',
        'Let’s try another one.',
      ];
    }
    return practiceSupport;
  }

  // 7. Suppress chips outside English Practice when intent cannot be inferred reliably.
  return const [];
}
