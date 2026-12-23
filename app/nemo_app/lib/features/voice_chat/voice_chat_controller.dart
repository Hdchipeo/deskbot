import 'dart:async';

import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/models/nemo_models.dart';
import '../../core/network/api_client.dart';
import '../../core/network/ws_client.dart';

class VoiceChatState {
  const VoiceChatState({
    required this.deviceId,
    this.messages = const [],
    this.loading = false,
    this.loadingMore = false,
    this.clearing = false,
    this.hasMore = false,
    this.error,
  });

  final String deviceId;
  final List<VoiceTranscriptMessage> messages;
  final bool loading;
  final bool loadingMore;
  final bool clearing;
  final bool hasMore;
  final String? error;

  VoiceChatState copyWith({
    List<VoiceTranscriptMessage>? messages,
    bool? loading,
    bool? loadingMore,
    bool? clearing,
    bool? hasMore,
    String? error,
    bool clearError = false,
  }) =>
      VoiceChatState(
        deviceId: deviceId,
        messages: messages ?? this.messages,
        loading: loading ?? this.loading,
        loadingMore: loadingMore ?? this.loadingMore,
        clearing: clearing ?? this.clearing,
        hasMore: hasMore ?? this.hasMore,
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

class VoiceChatController extends StateNotifier<VoiceChatState> {
  VoiceChatController({
    required this.deviceId,
    NemoApiClient? api,
    NemoWsClient? ws,
    TranscriptFetcher? fetcher,
    TranscriptClearer? clearer,
  })  : _api = api,
        _fetcher = fetcher,
        _clearer = clearer,
        super(VoiceChatState(deviceId: deviceId)) {
    if (ws != null) {
      _wsSub = ws.events.listen(_onWsEvent);
    }
  }

  final String deviceId;
  final NemoApiClient? _api;
  final TranscriptFetcher? _fetcher;
  final TranscriptClearer? _clearer;
  StreamSubscription<Map<String, dynamic>>? _wsSub;
  int _reqSeq = 0;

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
      state = state.copyWith(messages: const [], hasMore: false);
    }
  }

  void _mergeMessages(List<VoiceTranscriptMessage> incoming) {
    final map = <String, VoiceTranscriptMessage>{
      for (final m in state.messages) m.id: m,
    };
    for (final m in incoming) {
      if (m.id.isEmpty || m.deviceId != deviceId) continue;
      map[m.id] = m;
    }
    final sorted = map.values.toList()
      ..sort((a, b) {
        final cmp = a.createdAtMs.compareTo(b.createdAtMs);
        return cmp != 0 ? cmp : a.id.compareTo(b.id);
      });
    state = state.copyWith(messages: sorted);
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

  Future<void> loadInitial() async {
    if (deviceId.isEmpty) return;
    final seq = ++_reqSeq;
    state = state.copyWith(loading: true, clearError: true);
    try {
      final result = await _fetch(deviceId, limit: 60);
      if (!mounted || seq != _reqSeq) return;
      state = state.copyWith(
        loading: false,
        hasMore: result.hasMore,
        messages: result.messages,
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
      state = state.copyWith(loadingMore: false, hasMore: result.hasMore);
    } catch (_) {
      if (!mounted || seq != _reqSeq) return;
      state = state.copyWith(loadingMore: false);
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
    _wsSub?.cancel();
    super.dispose();
  }
}
