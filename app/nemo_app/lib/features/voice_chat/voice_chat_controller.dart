import 'dart:async';

import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/models/nemo_models.dart';
import '../../core/network/api_client.dart';
import '../../core/network/ws_client.dart';

class VoiceChatState {
  const VoiceChatState({
    required this.deviceId,
    this.messages = const [],
    this.historyMessageIds = const {},
    this.loaded = false,
    this.loading = false,
    this.loadingMore = false,
    this.sending = false,
    this.clearing = false,
    this.hasMore = false,
    this.showOnRobot = false,
    this.error,
  });

  final String deviceId;
  final List<VoiceTranscriptMessage> messages;
  /// IDs loaded from server history (`loadInitial` / `loadOlder`) so the UI
  /// renders pre-existing messages immediately without typewriter animation.
  final Set<String> historyMessageIds;
  final bool loaded;
  final bool loading;
  final bool loadingMore;
  final bool sending;
  final bool clearing;
  final bool hasMore;
  final bool showOnRobot;
  final String? error;

  VoiceChatState copyWith({
    List<VoiceTranscriptMessage>? messages,
    Set<String>? historyMessageIds,
    bool? loaded,
    bool? loading,
    bool? loadingMore,
    bool? sending,
    bool? clearing,
    bool? hasMore,
    bool? showOnRobot,
    String? error,
    bool clearError = false,
  }) =>
      VoiceChatState(
        deviceId: deviceId,
        messages: messages ?? this.messages,
        historyMessageIds: historyMessageIds ?? this.historyMessageIds,
        loaded: loaded ?? this.loaded,
        loading: loading ?? this.loading,
        loadingMore: loadingMore ?? this.loadingMore,
        sending: sending ?? this.sending,
        clearing: clearing ?? this.clearing,
        hasMore: hasMore ?? this.hasMore,
        showOnRobot: showOnRobot ?? this.showOnRobot,
        error: clearError ? null : (error ?? this.error),
      );
}

typedef TranscriptFetcher
    = Future<({List<VoiceTranscriptMessage> messages, bool hasMore})> Function(
  String deviceId, {
  int limit,
  int? before,
});
typedef TranscriptClearer = Future<void> Function(String deviceId);
typedef ChatSender = Future<
    ({
      VoiceTranscriptMessage userMessage,
      VoiceTranscriptMessage assistantMessage,
      bool shownOnRobot,
    })> Function(
  String deviceId,
  String text, {
  required String clientMsgId,
  required bool showOnRobot,
});

class VoiceChatController extends StateNotifier<VoiceChatState> {
  VoiceChatController({
    required this.deviceId,
    NemoApiClient? api,
    NemoWsClient? ws,
    TranscriptFetcher? fetcher,
    TranscriptClearer? clearer,
    ChatSender? sender,
    this.partialStaleTimeout = const Duration(seconds: 25),
  })  : _api = api,
        _fetcher = fetcher,
        _clearer = clearer,
        _sender = sender,
        super(VoiceChatState(deviceId: deviceId)) {
    if (ws != null) {
      _wsSub = ws.events.listen(_onWsEvent);
      _wsStateSub = ws.connectionStates.listen(_onWsState);
    }
  }

  final String deviceId;
  final NemoApiClient? _api;
  final TranscriptFetcher? _fetcher;
  final TranscriptClearer? _clearer;
  final ChatSender? _sender;
  final Duration partialStaleTimeout;
  StreamSubscription<Map<String, dynamic>>? _wsSub;
  StreamSubscription<WsConnectionState>? _wsStateSub;
  Timer? _partialStaleTimer;
  final Map<String, int> _partialEpoch = {};
  bool _sawWsDisconnect = false;
  int _reqSeq = 0;

  void _onWsState(WsConnectionState connState) {
    if (!mounted || deviceId.isEmpty) return;
    if (connState != WsConnectionState.connected) {
      _sawWsDisconnect = true;
      return;
    }
    final hasPartial = state.messages.any((m) => m.partial);
    if (_sawWsDisconnect || (state.loaded && hasPartial)) {
      _sawWsDisconnect = false;
      unawaited(_reconcileFromServer(staleSnapshot: null));
    }
  }

  void _schedulePartialWatchdog() {
    _partialStaleTimer?.cancel();
    _partialStaleTimer = null;
    if (!mounted) return;
    final snapshot = <String, int>{
      for (final m in state.messages)
        if (m.partial) m.id: _partialEpoch[m.id] ?? 0,
    };
    if (snapshot.isEmpty) {
      _partialEpoch.clear();
      return;
    }
    _partialStaleTimer = Timer(partialStaleTimeout, () {
      unawaited(_reconcileFromServer(staleSnapshot: snapshot));
    });
  }

  Future<void> _reconcileFromServer({Map<String, int>? staleSnapshot}) async {
    if (!mounted || deviceId.isEmpty) return;
    try {
      final result = await _fetch(deviceId, limit: 60);
      if (!mounted) return;
      _mergeMessages(result.messages);
    } catch (_) {
      // Ignore transient fetch error; fallback below clears genuinely stale partials.
    }
    if (!mounted || staleSnapshot == null) return;
    var changed = false;
    final updated = state.messages.map((m) {
      if (!m.partial) return m;
      final expectedEpoch = staleSnapshot[m.id];
      if (expectedEpoch != null && (_partialEpoch[m.id] ?? 0) == expectedEpoch) {
        changed = true;
        _partialEpoch.remove(m.id);
        return VoiceTranscriptMessage(
          id: m.id,
          deviceId: m.deviceId,
          sessionId: m.sessionId,
          role: m.role,
          text: m.text,
          interrupted: true,
          partial: false,
          replySuggestions: const [],
          createdAtMs: m.createdAtMs,
        );
      }
      return m;
    }).toList();
    if (changed) {
      state = state.copyWith(messages: updated);
    }
    _schedulePartialWatchdog();
  }

  void _onWsEvent(Map<String, dynamic> ev) {
    if (!mounted || deviceId.isEmpty) return;
    if (ev['device_id'] != deviceId) return;
    final type = ev['type'] as String? ?? '';
    if (type == 'voice_transcript') {
      final raw = ev['message'];
      if (raw is! Map) return;
      final msg =
          VoiceTranscriptMessage.fromJson(Map<String, dynamic>.from(raw));
      if (msg.id.isEmpty || msg.text.isEmpty || msg.deviceId != deviceId) {
        return;
      }
      _mergeMessages([msg]);
    } else if (type == 'voice_transcripts_cleared') {
      _partialEpoch.clear();
      _partialStaleTimer?.cancel();
      _partialStaleTimer = null;
      state = state.copyWith(
        messages: const [],
        historyMessageIds: const {},
        hasMore: false,
      );
    }
  }

  void _mergeMessages(List<VoiceTranscriptMessage> incoming) {
    final map = <String, VoiceTranscriptMessage>{
      for (final m in state.messages) m.id: m,
    };
    for (final m in incoming) {
      if (m.id.isEmpty || m.deviceId != deviceId) continue;
      final existing = map[m.id];
      if (existing != null) {
        // Ignore stale partial packet arriving after a finalized message.
        if (!existing.partial && m.partial) continue;
        // Preserve already-shown user text on reconcile/replay.
        final nextText = existing.isUser && m.isUser && m.text.isEmpty
            ? existing.text
            : m.text;
        final nextSuggestions = (m.partial || m.interrupted)
            ? const <String>[]
            : (m.replySuggestions.isNotEmpty
                ? m.replySuggestions
                : existing.replySuggestions);
        map[m.id] = VoiceTranscriptMessage(
          id: m.id,
          deviceId: m.deviceId,
          sessionId: m.sessionId,
          role: m.role,
          text: nextText,
          interrupted: m.interrupted,
          partial: m.partial,
          replySuggestions: nextSuggestions,
          createdAtMs: existing.createdAtMs,
        );
      } else {
        map[m.id] = m;
      }
      if (map[m.id]!.partial) {
        _partialEpoch[m.id] = (_partialEpoch[m.id] ?? 0) + 1;
      } else {
        _partialEpoch.remove(m.id);
      }
    }
    final sorted = map.values.toList()
      ..sort((a, b) {
        final cmp = a.createdAtMs.compareTo(b.createdAtMs);
        return cmp != 0 ? cmp : a.id.compareTo(b.id);
      });
    state = state.copyWith(messages: sorted);
    _schedulePartialWatchdog();
  }

  void toggleShowOnRobot() {
    if (!mounted) return;
    state = state.copyWith(showOnRobot: !state.showOnRobot);
  }

  Future<({List<VoiceTranscriptMessage> messages, bool hasMore})> _fetch(
    String targetId, {
    int limit = 60,
    int? before,
  }) async {
    if (_fetcher != null) {
      return _fetcher(targetId, limit: limit, before: before);
    }
    final api = _api;
    if (api == null) {
      return (messages: const <VoiceTranscriptMessage>[], hasMore: false);
    }
    final resp = await api.raw.get<Map<String, dynamic>>(
      '/api/v1/devices/${Uri.encodeComponent(targetId)}/voice-transcripts',
      queryParameters: {
        'limit': limit,
        if (before != null) 'before': before,
      },
    );
    final rawList = (resp.data?['messages'] as List<dynamic>?) ?? const [];
    final list = rawList
        .whereType<Map>()
        .map((m) =>
            VoiceTranscriptMessage.fromJson(Map<String, dynamic>.from(m)))
        .where((m) => m.id.isNotEmpty && m.deviceId == targetId)
        .toList();
    return (messages: list, hasMore: resp.data?['has_more'] == true);
  }

  Future<
      ({
        VoiceTranscriptMessage userMessage,
        VoiceTranscriptMessage assistantMessage,
        bool shownOnRobot,
      })> _send(
    String targetId,
    String text, {
    required String clientMsgId,
    required bool showOnRobot,
  }) async {
    if (_sender != null) {
      return _sender(
        targetId,
        text,
        clientMsgId: clientMsgId,
        showOnRobot: showOnRobot,
      );
    }
    final api = _api;
    if (api == null) {
      throw StateError('Chưa sẵn sàng kết nối tới máy chủ');
    }
    final resp = await api.raw.post<Map<String, dynamic>>(
      '/api/v1/devices/${Uri.encodeComponent(targetId)}/voice-chat',
      data: {
        'text': text,
        'client_msg_id': clientMsgId,
        'show_on_robot': showOnRobot,
      },
    );
    final rawUser = resp.data?['user_message'];
    final rawAssistant = resp.data?['assistant_message'];
    if (rawUser is! Map || rawAssistant is! Map) {
      throw StateError('Phản hồi trò chuyện không hợp lệ');
    }
    return (
      userMessage:
          VoiceTranscriptMessage.fromJson(Map<String, dynamic>.from(rawUser)),
      assistantMessage: VoiceTranscriptMessage.fromJson(
          Map<String, dynamic>.from(rawAssistant)),
      shownOnRobot: resp.data?['shown_on_robot'] == true,
    );
  }

  Future<void> ensureLoaded() async {
    if (state.loaded || state.loading) return;
    await loadInitial();
  }

  Future<void> loadInitial() async {
    if (deviceId.isEmpty) return;
    final seq = ++_reqSeq;
    state = state.copyWith(loading: true, clearError: true);
    try {
      final result = await _fetch(deviceId, limit: 60);
      if (!mounted || seq != _reqSeq) return;
      state = state.copyWith(
        loaded: true,
        loading: false,
        hasMore: result.hasMore,
        messages: result.messages,
        historyMessageIds: {for (final m in result.messages) m.id},
        clearError: true,
      );
    } catch (_) {
      if (!mounted || seq != _reqSeq) return;
      state = state.copyWith(
        loading: false,
        error: 'Chưa tải được lịch sử thoại. Kéo xuống để thử lại.',
      );
    }
  }

  Future<void> loadOlder() async {
    if (deviceId.isEmpty ||
        state.loadingMore ||
        !state.hasMore ||
        state.messages.isEmpty) {
      return;
    }
    final seq = ++_reqSeq;
    final oldest = state.messages.first.createdAtMs;
    state = state.copyWith(loadingMore: true, clearError: true);
    try {
      final result = await _fetch(deviceId, limit: 60, before: oldest);
      if (!mounted || seq != _reqSeq) return;
      _mergeMessages(result.messages);
      state = state.copyWith(
        loadingMore: false,
        hasMore: result.hasMore,
        historyMessageIds: {
          ...state.historyMessageIds,
          for (final m in result.messages) m.id,
        },
      );
    } catch (_) {
      if (!mounted || seq != _reqSeq) return;
      state = state.copyWith(loadingMore: false);
    }
  }

  Future<bool> sendMessage(String rawText) async {
    final text = rawText.trim();
    if (text.isEmpty ||
        text.length > 1000 ||
        deviceId.isEmpty ||
        state.sending) {
      return false;
    }
    final nowMs = DateTime.now().millisecondsSinceEpoch;
    final clientMsgId = 'chat_${nowMs}_u';
    final optimistic = VoiceTranscriptMessage(
      id: clientMsgId,
      deviceId: deviceId,
      sessionId: 'chat_pending',
      role: 'user',
      text: text,
      createdAtMs: nowMs,
    );
    _mergeMessages([optimistic]);
    state = state.copyWith(sending: true, clearError: true);

    try {
      final result = await _send(
        deviceId,
        text,
        clientMsgId: clientMsgId,
        showOnRobot: state.showOnRobot,
      );
      if (!mounted) return true;
      _mergeMessages([result.userMessage, result.assistantMessage]);
      state = state.copyWith(sending: false, clearError: true);
      return true;
    } catch (_) {
      if (!mounted) return false;
      final remaining =
          state.messages.where((m) => m.id != clientMsgId).toList();
      state = state.copyWith(
        messages: remaining,
        sending: false,
        error: 'Chưa gửi được tin nhắn tới Nemo. Vui lòng thử lại.',
      );
      return false;
    }
  }

  Future<bool> clearHistory() async {
    if (deviceId.isEmpty || state.clearing) return false;
    final seq = ++_reqSeq;
    state = state.copyWith(clearing: true, clearError: true);
    try {
      if (_clearer != null) {
        await _clearer(deviceId);
      } else {
        await _api?.raw.delete<Map<String, dynamic>>(
          '/api/v1/devices/${Uri.encodeComponent(deviceId)}/voice-transcripts',
        );
      }
      if (!mounted || seq != _reqSeq) return true;
      state = state.copyWith(
        clearing: false,
        messages: const [],
        historyMessageIds: const {},
        hasMore: false,
        clearError: true,
      );
      return true;
    } catch (_) {
      if (!mounted || seq != _reqSeq) return false;
      state = state.copyWith(
        clearing: false,
        error: 'Không xóa được lịch sử thoại. Vui lòng thử lại.',
      );
      return false;
    }
  }

  @override
  void dispose() {
    _partialStaleTimer?.cancel();
    _wsStateSub?.cancel();
    _wsSub?.cancel();
    super.dispose();
  }
}
