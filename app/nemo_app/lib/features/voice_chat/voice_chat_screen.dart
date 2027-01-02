import 'dart:async';

import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/config/app_config.dart';
import '../../core/models/nemo_models.dart';
import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';
import 'english_reply_suggestions.dart';

/// Returns true only for the known firmware/gateway wake prompt so it renders
/// as a localized Vietnamese status pill rather than an English assistant bubble.
/// Never alters stored transcript history or arbitrary English conversation.
bool isKnownWakePrompt(VoiceTranscriptMessage message) {
  if (message.isUser) return false;
  final normalized = message.text.trim().toLowerCase();
  return normalized == 'say "nemo" to wake me.' ||
      normalized == 'say “nemo” to wake me.' ||
      normalized == 'say nemo to wake me.';
}

/// iMessage / Apple Messages style view displaying live voice transcripts
/// synced between the active Deskbot Nemo robot and its owner, plus interactive
/// text chat with Nemo powered by Workers AI.
class VoiceChatScreen extends ConsumerStatefulWidget {
  const VoiceChatScreen({
    super.key,
    this.enableEnglishReplySuggestions,
    this.voicePresetLoader,
  });

  /// Optional override for tests/staged toggles; defaults to [AppConfig.englishReplySuggestionsEnabled].
  final bool? enableEnglishReplySuggestions;

  /// Optional async reader returning the active device's voice preset
  /// (e.g. `'english_practice'` or `'vi_general'`). Defaults to owner-scoped
  /// `GET /api/v1/devices/:id/voice-config`.
  final Future<String?> Function(String deviceId)? voicePresetLoader;

  @override
  ConsumerState<VoiceChatScreen> createState() => _VoiceChatScreenState();
}

class _VoiceChatScreenState extends ConsumerState<VoiceChatScreen> {
  final ScrollController _scrollController = ScrollController();
  final TextEditingController _inputController = TextEditingController();
  final FocusNode _inputFocus = FocusNode();
  StreamSubscription<Map<String, dynamic>>? _wsSub;
  String? _loadedDeviceId;
  int? _loadedOwnershipVersion;
  String? _voicePreset;
  String? _activeSessionId;
  String? _dismissedTurnId;
  int _presetReqSeq = 0;
  int _lastMsgCount = 0;
  String _lastTailSignature = '';
  bool _lastSending = false;
  bool _hasDraft = false;
  bool _isNearBottom = true;
  bool _showNewMessagesPill = false;
  bool _pendingUserScroll = false;

  bool get _suggestionsFeatureEnabled =>
      widget.enableEnglishReplySuggestions ??
      AppConfig.englishReplySuggestionsEnabled;

  @override
  void initState() {
    super.initState();
    _scrollController.addListener(_onScroll);
    _inputController.addListener(() {
      final next = _inputController.text.trim().isNotEmpty;
      if (next != _hasDraft && mounted) {
        setState(() => _hasDraft = next);
      }
    });
    _wsSub = ref.read(wsClientProvider).events.listen(_onWsEvent);
    WidgetsBinding.instance.addPostFrameCallback((_) => _ensureLoaded());
  }

  @override
  void dispose() {
    _wsSub?.cancel();
    _scrollController.removeListener(_onScroll);
    _scrollController.dispose();
    _inputController.dispose();
    _inputFocus.dispose();
    super.dispose();
  }

  void _onWsEvent(Map<String, dynamic> event) {
    if (!mounted) return;
    if (event['type'] == 'voice_config_updated' &&
        event['device_id'] == _loadedDeviceId &&
        _loadedDeviceId != null) {
      unawaited(_loadVoicePreset(_loadedDeviceId!, cancelOnPresetChange: true));
    }
  }

  Future<void> _loadVoicePreset(
    String deviceId, {
    bool cancelOnPresetChange = false,
  }) async {
    if (!_suggestionsFeatureEnabled || deviceId.isEmpty) return;
    final seq = ++_presetReqSeq;
    String? nextPreset;
    try {
      if (widget.voicePresetLoader != null) {
        nextPreset = await widget.voicePresetLoader!(deviceId);
      } else {
        final resp = await ref.read(apiClientProvider).raw.get<Map<String, dynamic>>(
              '/api/v1/devices/${Uri.encodeComponent(deviceId)}/voice-config',
            );
        final raw = resp.data?['config'];
        if (raw is Map && raw['preset'] is String) {
          nextPreset = raw['preset'] as String;
        }
      }
    } catch (_) {
      // Non-blocking: never interfere with chat, audio, or subtitles.
      return;
    }
    if (!mounted || seq != _presetReqSeq || deviceId != _loadedDeviceId) return;
    if (nextPreset != _voicePreset) {
      final tailId = ref.read(voiceChatControllerProvider).messages.isEmpty
          ? null
          : ref.read(voiceChatControllerProvider).messages.last.id;
      setState(() {
        _voicePreset = nextPreset;
        if (cancelOnPresetChange && tailId != null) {
          _dismissedTurnId = tailId;
        }
      });
    }
  }

  void _onScroll() {
    if (!_scrollController.hasClients) return;
    final pos = _scrollController.position;
    final near = (pos.maxScrollExtent - pos.pixels) < 120;
    if (near != _isNearBottom) {
      _isNearBottom = near;
      if (near && _showNewMessagesPill && mounted) {
        setState(() => _showNewMessagesPill = false);
      }
    }
  }

  void _ensureLoaded() {
    if (!mounted) return;
    final dev = ref.read(deviceControllerProvider);
    final activeId = dev.activeDeviceId;
    final epoch = dev.activeDevice?.ownershipVersion;
    final deviceChanged = activeId != _loadedDeviceId;
    final epochChanged = epoch != _loadedOwnershipVersion;
    if (activeId != null &&
        activeId.isNotEmpty &&
        (deviceChanged || epochChanged)) {
      _loadedDeviceId = activeId;
      _loadedOwnershipVersion = epoch;
      _voicePreset = null;
      _activeSessionId = null;
      _dismissedTurnId = null;
      _lastMsgCount = 0;
      _lastTailSignature = '';
      ref.read(voiceChatControllerProvider.notifier).ensureLoaded();
      unawaited(_loadVoicePreset(activeId));
    } else if (activeId == null || activeId.isEmpty) {
      _loadedDeviceId = null;
      _loadedOwnershipVersion = null;
      _voicePreset = null;
      _activeSessionId = null;
      _dismissedTurnId = null;
    }
  }

  void _scrollToBottom({bool animated = true}) {
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (!mounted || !_scrollController.hasClients) return;
      final reduceMotion = MediaQuery.disableAnimationsOf(context);
      final target = _scrollController.position.maxScrollExtent;
      if (animated && !reduceMotion) {
        _scrollController.animateTo(
          target,
          duration: const Duration(milliseconds: 220),
          curve: Curves.easeOutCubic,
        );
      } else {
        _scrollController.jumpTo(target);
      }
      if (_showNewMessagesPill && mounted) {
        setState(() => _showNewMessagesPill = false);
      }
      _isNearBottom = true;
    });
  }

  Future<void> _handleSend() async {
    final text = _inputController.text.trim();
    if (text.isEmpty) return;
    final chatState = ref.read(voiceChatControllerProvider);
    if (chatState.sending) return;
    if (chatState.messages.isNotEmpty) {
      _dismissedTurnId = chatState.messages.last.id;
    }
    _inputController.clear();
    _pendingUserScroll = true;
    final ok =
        await ref.read(voiceChatControllerProvider.notifier).sendMessage(text);
    if (!mounted) return;
    if (!ok) {
      if (_inputController.text.isEmpty) {
        _inputController.text = text;
        _inputController.selection =
            TextSelection.collapsed(offset: text.length);
      }
      final err = ref.read(voiceChatControllerProvider).error ??
          'Chưa gửi được tin nhắn tới Nemo.';
      ScaffoldMessenger.of(context)
        ..clearSnackBars()
        ..showSnackBar(SnackBar(content: Text(err)));
    }
  }

  Future<void> _confirmClear() async {
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (ctx) => AlertDialog(
        title: const Text('Xóa lịch sử thoại?'),
        content: const Text(
          'Toàn bộ văn bản hội thoại đã đồng bộ với robot này sẽ bị xóa khỏi đám mây.',
        ),
        actions: [
          TextButton(
            onPressed: () => Navigator.of(ctx).pop(false),
            child: const Text('Hủy'),
          ),
          FilledButton(
            style: FilledButton.styleFrom(backgroundColor: NemoTheme.danger),
            onPressed: () => Navigator.of(ctx).pop(true),
            child: const Text('Xóa'),
          ),
        ],
      ),
    );
    if (confirmed != true || !mounted) return;
    final ok =
        await ref.read(voiceChatControllerProvider.notifier).clearHistory();
    if (mounted) {
      ScaffoldMessenger.of(context)
        ..clearSnackBars()
        ..showSnackBar(
          SnackBar(
            content: Text(
              ok ? 'Đã xóa lịch sử thoại' : 'Không xóa được lịch sử thoại',
            ),
          ),
        );
    }
  }

  String _formatDividerTime(DateTime dt) {
    final now = DateTime.now();
    final today = DateTime(now.year, now.month, now.day);
    final msgDay = DateTime(dt.year, dt.month, dt.day);
    final hh = dt.hour.toString().padLeft(2, '0');
    final mm = dt.minute.toString().padLeft(2, '0');
    if (msgDay == today) {
      return 'Hôm nay, $hh:$mm';
    }
    if (msgDay == today.subtract(const Duration(days: 1))) {
      return 'Hôm qua, $hh:$mm';
    }
    final dd = dt.day.toString().padLeft(2, '0');
    final mo = dt.month.toString().padLeft(2, '0');
    return '$dd/$mo, $hh:$mm';
  }

  bool _needsDivider(
    List<VoiceTranscriptMessage> messages,
    int index,
  ) {
    if (isKnownWakePrompt(messages[index])) return false;
    if (index == 0) return true;
    final prevMsg = messages[index - 1];
    if (isKnownWakePrompt(prevMsg)) {
      return index == 1 ? true : _needsDivider(messages, index - 1);
    }
    final prev = prevMsg.createdAt;
    final cur = messages[index].createdAt;
    if (prev.year != cur.year ||
        prev.month != cur.month ||
        prev.day != cur.day) {
      return true;
    }
    return cur.difference(prev).inMinutes >= 10;
  }

  @override
  Widget build(BuildContext context) {
    final colors = context.nemoColors;
    final devState = ref.watch(deviceControllerProvider);
    final chatState = ref.watch(voiceChatControllerProvider);
    final activeId = devState.activeDeviceId;
    final activeEpoch = devState.activeDevice?.ownershipVersion;

    if (activeId != _loadedDeviceId || activeEpoch != _loadedOwnershipVersion) {
      WidgetsBinding.instance.addPostFrameCallback((_) => _ensureLoaded());
    }

    final tailSig = chatState.messages.isEmpty
        ? ''
        : '${chatState.messages.last.id}:${chatState.messages.last.text.length}:${chatState.messages.last.partial}';
    final hasNewMessage = chatState.messages.length > _lastMsgCount;
    final tailChanged = tailSig != _lastTailSignature;
    final startedSending = chatState.sending && !_lastSending;
    final firstFill = _lastMsgCount == 0 && chatState.messages.isNotEmpty && !chatState.sending;

    if (firstFill || _pendingUserScroll || startedSending) {
      _pendingUserScroll = false;
      _scrollToBottom(animated: !firstFill);
    } else if (hasNewMessage || tailChanged) {
      if (_isNearBottom) {
        _scrollToBottom(animated: true);
      } else if (hasNewMessage && !_showNewMessagesPill) {
        WidgetsBinding.instance.addPostFrameCallback((_) {
          if (mounted && !_isNearBottom && !_showNewMessagesPill) {
            setState(() => _showNewMessagesPill = true);
          }
        });
      }
    }
    _lastMsgCount = chatState.messages.length;
    _lastTailSignature = tailSig;
    _lastSending = chatState.sending;

    final syncColor = devState.ready
        ? colors.success
        : colors.textMuted;
    final syncLabel = devState.ready
        ? 'Trực tuyến'
        : (devState.wsState.name == 'connected'
            ? 'Robot ngoại tuyến'
            : 'Ngoại tuyến');

    final canCompose = activeId != null && activeId.isNotEmpty;
    final canSend = canCompose && _hasDraft && !chatState.sending;
    final reduceMotion = MediaQuery.disableAnimationsOf(context);
    final isOnline = devState.ready || devState.wsState.name == 'connected';
    // Track latest active session so older-session turns never resurface chips.
    for (var i = chatState.messages.length - 1; i >= 0; i--) {
      final candidate = chatState.messages[i];
      if (!isKnownWakePrompt(candidate) && candidate.sessionId.isNotEmpty) {
        _activeSessionId = candidate.sessionId;
        break;
      }
    }
    final suggestions = canCompose
        ? buildEnglishReplySuggestions(
            messages: chatState.messages,
            sending: chatState.sending,
            enabled: _suggestionsFeatureEnabled,
            online: isOnline,
            englishPracticeMode: _voicePreset == 'english_practice',
            activeSessionId: _activeSessionId,
            dismissedTurnId: _dismissedTurnId,
          )
        : const <String>[];

    return Column(
      children: [
        // Compact non-redundant status bar (robot name lives in shell header)
        Container(
          padding: const EdgeInsets.symmetric(horizontal: 14, vertical: 6),
          decoration: BoxDecoration(
            color: colors.surface,
            border:
                Border(bottom: BorderSide(color: colors.border, width: 0.7)),
          ),
          child: Row(
            children: [
              const _NemoAvatar(size: 30),
              const SizedBox(width: 10),
              Container(
                width: 7,
                height: 7,
                decoration: BoxDecoration(
                  color: syncColor,
                  shape: BoxShape.circle,
                ),
              ),
              const SizedBox(width: 6),
              Expanded(
                child: Text(
                  syncLabel,
                  maxLines: 1,
                  overflow: TextOverflow.ellipsis,
                  style: TextStyle(
                    fontSize: 12.5,
                    fontWeight: FontWeight.w500,
                    color: colors.textSecondary,
                  ),
                ),
              ),
              IconButton(
                tooltip: 'Làm mới hội thoại',
                constraints: const BoxConstraints(minWidth: 44, minHeight: 44),
                onPressed: chatState.loading
                    ? null
                    : () => ref
                        .read(voiceChatControllerProvider.notifier)
                        .loadInitial(),
                icon: Icon(CupertinoIcons.refresh,
                    size: 19, color: colors.textPrimary),
              ),
              PopupMenuButton<String>(
                tooltip: 'Tùy chọn hội thoại',
                constraints: const BoxConstraints(minWidth: 44, minHeight: 44),
                icon: Icon(CupertinoIcons.ellipsis,
                    size: 20, color: colors.textSecondary),
                onSelected: (value) {
                  if (value == 'clear') {
                    _confirmClear();
                  } else if (value == 'show_on_robot') {
                    ref
                        .read(voiceChatControllerProvider.notifier)
                        .toggleShowOnRobot();
                  }
                },
                itemBuilder: (_) => [
                  if (devState.ready)
                    PopupMenuItem<String>(
                      value: 'show_on_robot',
                      child: Row(
                        children: [
                          Icon(
                            chatState.showOnRobot
                                ? CupertinoIcons.checkmark_circle_fill
                                : CupertinoIcons.circle,
                            size: 18,
                            color: chatState.showOnRobot
                                ? colors.accent
                                : colors.textSecondary,
                          ),
                          const SizedBox(width: 10),
                          const Text('Hiện trên màn hình Nemo'),
                        ],
                      ),
                    ),
                  PopupMenuItem<String>(
                    value: 'clear',
                    enabled: chatState.messages.isNotEmpty && !chatState.clearing,
                    child: Row(
                      children: [
                        Icon(CupertinoIcons.trash,
                            size: 18, color: colors.danger),
                        const SizedBox(width: 10),
                        Text(
                          'Xóa lịch sử thoại',
                          style: TextStyle(color: colors.danger),
                        ),
                      ],
                    ),
                  ),
                ],
              ),
            ],
          ),
        ),

        // Messages area with floating "Tin nhắn mới" pill when scrolled up
        Expanded(
          child: Stack(
            children: [
              Container(
                color: colors.canvas,
                child: !canCompose
                    ? const _EmptyChatState(
                        title: 'Chưa chọn robot Deskbot',
                        subtitle:
                            'Hãy ghép nối hoặc chọn một thiết bị để trò chuyện trực tiếp với Nemo.',
                      )
                    : chatState.loading && chatState.messages.isEmpty
                        ? const Center(child: CircularProgressIndicator())
                        : chatState.messages.isEmpty && !chatState.sending
                            ? RefreshIndicator(
                                onRefresh: () => ref
                                    .read(voiceChatControllerProvider.notifier)
                                    .loadInitial(),
                                child: ListView(
                                  physics:
                                      const AlwaysScrollableScrollPhysics(),
                                  children: [
                                    if (chatState.error != null)
                                      Padding(
                                        padding: const EdgeInsets.all(16),
                                        child: Text(
                                          chatState.error!,
                                          textAlign: TextAlign.center,
                                          style:
                                              TextStyle(color: colors.danger),
                                        ),
                                      ),
                                    const SizedBox(height: 80),
                                    const _EmptyChatState(
                                      title: 'Chưa có cuộc trò chuyện nào',
                                      subtitle:
                                          'Gọi ‘Nemo’ để đánh thức hoặc gõ tin nhắn ngay bên dưới để trò chuyện trực tiếp.',
                                    ),
                                  ],
                                ),
                              )
                            : RefreshIndicator(
                                onRefresh: () => ref
                                    .read(voiceChatControllerProvider.notifier)
                                    .loadInitial(),
                                child: ListView.builder(
                                  controller: _scrollController,
                                  physics:
                                      const AlwaysScrollableScrollPhysics(),
                                  padding:
                                      const EdgeInsets.fromLTRB(12, 12, 12, 16),
                                  itemCount: chatState.messages.length +
                                      (chatState.hasMore ? 1 : 0) +
                                      (chatState.sending ? 1 : 0),
                                  itemBuilder: (context, rawIndex) {
                                    if (chatState.hasMore && rawIndex == 0) {
                                      return Padding(
                                        padding:
                                            const EdgeInsets.only(bottom: 10),
                                        child: Center(
                                          child: TextButton(
                                            onPressed: chatState.loadingMore
                                                ? null
                                                : () => ref
                                                    .read(
                                                        voiceChatControllerProvider
                                                            .notifier)
                                                    .loadOlder(),
                                            child: Text(
                                              chatState.loadingMore
                                                  ? 'Đang tải…'
                                                  : 'Tải thêm tin nhắn cũ',
                                            ),
                                          ),
                                        ),
                                      );
                                    }
                                    final index =
                                        rawIndex - (chatState.hasMore ? 1 : 0);
                                    if (chatState.sending &&
                                        index == chatState.messages.length) {
                                      return const Padding(
                                        padding:
                                            EdgeInsets.only(top: 4, bottom: 6),
                                        child: _TypingIndicatorBubble(),
                                      );
                                    }
                                    final msg = chatState.messages[index];
                                    if (isKnownWakePrompt(msg)) {
                                      return Padding(
                                        key: ValueKey('wake_${msg.id}'),
                                        padding: const EdgeInsets.symmetric(
                                            vertical: 8),
                                        child: Center(
                                          child: Container(
                                            padding: const EdgeInsets.symmetric(
                                                horizontal: 12, vertical: 6),
                                            decoration: BoxDecoration(
                                              color: colors.surface,
                                              borderRadius:
                                                  BorderRadius.circular(999),
                                              border: Border.all(
                                                  color: colors.border),
                                            ),
                                            child: Text(
                                              'Gọi ‘Nemo’ để đánh thức',
                                              style: TextStyle(
                                                fontSize: 12,
                                                fontWeight: FontWeight.w500,
                                                color: colors.textSecondary,
                                              ),
                                            ),
                                          ),
                                        ),
                                      );
                                    }

                                    final prevIsWake = index > 0 &&
                                        isKnownWakePrompt(
                                            chatState.messages[index - 1]);
                                    final nextIsWake =
                                        index < chatState.messages.length - 1 &&
                                            isKnownWakePrompt(
                                                chatState.messages[index + 1]);
                                    final isFirstInGroup = index == 0 ||
                                        prevIsWake ||
                                        chatState.messages[index - 1].role !=
                                            msg.role ||
                                        _needsDivider(
                                            chatState.messages, index);
                                    final isLastInGroup = index ==
                                            chatState.messages.length - 1 ||
                                        nextIsWake ||
                                        chatState.messages[index + 1].role !=
                                            msg.role ||
                                        _needsDivider(
                                            chatState.messages, index + 1);
                                    final showDivider = _needsDivider(
                                        chatState.messages, index);
                                    final isHistory = chatState
                                        .historyMessageIds
                                        .contains(msg.id);

                                    final row = Padding(
                                      padding: EdgeInsets.only(
                                        top: isFirstInGroup ? 4 : 2,
                                        bottom: isLastInGroup ? 6 : 2,
                                      ),
                                      child: _MessageBubbleRow(
                                        key: ValueKey('bubble_${msg.id}'),
                                        message: msg,
                                        isLastInGroup: isLastInGroup,
                                        animateReveal: !isHistory &&
                                            !msg.isUser &&
                                            !reduceMotion,
                                        onCopy: () async {
                                          await Clipboard.setData(
                                            ClipboardData(text: msg.text),
                                          );
                                          if (!context.mounted) return;
                                          ScaffoldMessenger.of(context)
                                            ..clearSnackBars()
                                            ..showSnackBar(
                                              const SnackBar(
                                                content: Text(
                                                    'Đã sao chép văn bản'),
                                                duration: Duration(seconds: 2),
                                              ),
                                            );
                                        },
                                      ),
                                    );

                                    final animatedRow =
                                        (!isHistory && !reduceMotion)
                                            ? _SmoothMessageEntrance(
                                                key: ValueKey('ent_${msg.id}'),
                                                child: row,
                                              )
                                            : row;

                                    return Column(
                                      key: ValueKey('msg_${msg.id}'),
                                      crossAxisAlignment:
                                          CrossAxisAlignment.stretch,
                                      children: [
                                        if (showDivider)
                                          Padding(
                                            padding: const EdgeInsets.symmetric(
                                                vertical: 10),
                                            child: Text(
                                              _formatDividerTime(msg.createdAt),
                                              textAlign: TextAlign.center,
                                              style: TextStyle(
                                                fontSize: 11.5,
                                                fontWeight: FontWeight.w500,
                                                color: colors.textSecondary,
                                              ),
                                            ),
                                          ),
                                        animatedRow,
                                      ],
                                    );
                                  },
                                ),
                              ),
              ),
              if (_showNewMessagesPill)
                Positioned(
                  bottom: 10,
                  left: 0,
                  right: 0,
                  child: Center(
                    child: Material(
                      elevation: 3,
                      borderRadius: BorderRadius.circular(999),
                      color: NemoTheme.accent,
                      child: InkWell(
                        key: const Key('new_messages_pill'),
                        borderRadius: BorderRadius.circular(999),
                        onTap: () => _scrollToBottom(animated: true),
                        child: const Padding(
                          padding: EdgeInsets.symmetric(
                              horizontal: 14, vertical: 8),
                          child: Row(
                            mainAxisSize: MainAxisSize.min,
                            children: [
                              Icon(CupertinoIcons.arrow_down,
                                  size: 14, color: NemoTheme.accentInk),
                              SizedBox(width: 6),
                              Text(
                                'Tin nhắn mới',
                                style: TextStyle(
                                  fontSize: 12.5,
                                  fontWeight: FontWeight.w700,
                                  color: NemoTheme.accentInk,
                                ),
                              ),
                            ],
                          ),
                        ),
                      ),
                    ),
                  ),
                ),
            ],
          ),
        ),

        // v1.2 feature-flagged English reply chips (fill editable draft, never auto-send)
        if (suggestions.isNotEmpty)
          Container(
            width: double.infinity,
            color: colors.surface,
            padding: const EdgeInsets.fromLTRB(12, 6, 12, 2),
            child: SingleChildScrollView(
              scrollDirection: Axis.horizontal,
              child: Row(
                children: [
                  for (var i = 0; i < suggestions.length; i++) ...[
                    if (i > 0) const SizedBox(width: 8),
                    ActionChip(
                      key: Key('english_reply_chip_$i'),
                      label: Text(
                        suggestions[i],
                        style: TextStyle(
                          fontFamily: NemoTheme.fontFamily,
                          fontSize: 12.5,
                          fontWeight: FontWeight.w500,
                          color: colors.textPrimary,
                        ),
                      ),
                      backgroundColor: colors.accentWash,
                      side: BorderSide(
                        color: colors.accent.withValues(alpha: 0.35),
                      ),
                      shape: const StadiumBorder(),
                      materialTapTargetSize: MaterialTapTargetSize.padded,
                      onPressed: () {
                        final draft = suggestions[i];
                        _inputController.value = TextEditingValue(
                          text: draft,
                          selection:
                              TextSelection.collapsed(offset: draft.length),
                        );
                        _inputFocus.requestFocus();
                      },
                    ),
                  ],
                ],
              ),
            ),
          ),

        // Interactive simplified iMessage composer bar
        Container(
          width: double.infinity,
          padding: const EdgeInsets.fromLTRB(12, 8, 12, 8),
          decoration: BoxDecoration(
            color: colors.surface,
            border: Border(top: BorderSide(color: colors.border, width: 0.7)),
          ),
          child: Row(
            crossAxisAlignment: CrossAxisAlignment.end,
            children: [
              Expanded(
                child: Container(
                  decoration: BoxDecoration(
                    color: colors.subtleSurface,
                    borderRadius: BorderRadius.circular(22),
                    border: Border.all(color: colors.border, width: 0.9),
                  ),
                  child: TextField(
                    controller: _inputController,
                    focusNode: _inputFocus,
                    enabled: canCompose,
                    minLines: 1,
                    maxLines: 4,
                    maxLength: 1000,
                    textInputAction: TextInputAction.send,
                    onSubmitted: (_) => _handleSend(),
                    decoration: InputDecoration(
                      hintText: 'Nhắn tin với Nemo…',
                      hintStyle: TextStyle(color: colors.textSecondary),
                      counterText: '',
                      isDense: true,
                      border: InputBorder.none,
                      contentPadding: const EdgeInsets.symmetric(
                          horizontal: 14, vertical: 9),
                    ),
                    style: TextStyle(fontSize: 15, color: colors.textPrimary),
                  ),
                ),
              ),
              const SizedBox(width: 8),
              Padding(
                padding: const EdgeInsets.only(bottom: 2),
                child: Semantics(
                  button: true,
                  enabled: canSend,
                  label: 'Gửi tin nhắn',
                  child: InkWell(
                    onTap: canSend ? _handleSend : null,
                    borderRadius: BorderRadius.circular(999),
                    child: Container(
                      width: 34,
                      height: 34,
                      decoration: BoxDecoration(
                        color: canSend
                            ? const Color(0xFF007AFF)
                            : colors.disabledBg,
                        shape: BoxShape.circle,
                      ),
                      child: Icon(
                        CupertinoIcons.arrow_up,
                        size: 18,
                        color: canSend ? Colors.white : colors.disabledInk,
                      ),
                    ),
                  ),
                ),
              ),
            ],
          ),
        ),
      ],
    );
  }
}

class _SmoothMessageEntrance extends StatefulWidget {
  const _SmoothMessageEntrance({super.key, required this.child});
  final Widget child;

  @override
  State<_SmoothMessageEntrance> createState() => _SmoothMessageEntranceState();
}

class _SmoothMessageEntranceState extends State<_SmoothMessageEntrance>
    with SingleTickerProviderStateMixin {
  late final AnimationController _ctrl = AnimationController(
    vsync: this,
    duration: const Duration(milliseconds: 180),
  )..forward();
  late final Animation<double> _opacity = CurvedAnimation(
    parent: _ctrl,
    curve: Curves.easeOut,
  );
  late final Animation<Offset> _slide = Tween<Offset>(
    begin: const Offset(0, 0.08),
    end: Offset.zero,
  ).animate(CurvedAnimation(parent: _ctrl, curve: Curves.easeOutCubic));

  @override
  void dispose() {
    _ctrl.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    return FadeTransition(
      opacity: _opacity,
      child: SlideTransition(position: _slide, child: widget.child),
    );
  }
}

/// Grapheme-cluster-safe progressive reveal text widget for live/new replies.
class _StreamingBubbleText extends StatefulWidget {
  const _StreamingBubbleText({
    required this.text,
    required this.partial,
    required this.interrupted,
    required this.animate,
    required this.style,
  });

  final String text;
  final bool partial;
  final bool interrupted;
  final bool animate;
  final TextStyle style;

  @override
  State<_StreamingBubbleText> createState() => _StreamingBubbleTextState();
}

class _StreamingBubbleTextState extends State<_StreamingBubbleText>
    with SingleTickerProviderStateMixin {
  late final AnimationController _controller = AnimationController(vsync: this)
    ..addListener(_onTick);
  late int _fromClusters;
  late int _visibleClusters;
  late List<String> _clusters;

  @override
  void initState() {
    super.initState();
    _clusters = widget.text.characters.toList(growable: false);
    if (!widget.animate || widget.interrupted || _clusters.isEmpty) {
      _fromClusters = _clusters.length;
      _visibleClusters = _clusters.length;
    } else {
      _fromClusters = 0;
      _visibleClusters = 0;
      _startReveal();
    }
  }

  @override
  void didUpdateWidget(covariant _StreamingBubbleText oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (widget.text != oldWidget.text) {
      final prevLen = _clusters.length;
      _clusters = widget.text.characters.toList(growable: false);
      if (!widget.animate || widget.interrupted) {
        _controller.stop();
        _fromClusters = _clusters.length;
        _visibleClusters = _clusters.length;
      } else if (_clusters.length < prevLen) {
        // Server text was revised/shortened — clamp immediately.
        _controller.stop();
        _fromClusters = _clusters.length;
        _visibleClusters = _clusters.length;
      } else if (_visibleClusters < _clusters.length) {
        _fromClusters = _visibleClusters;
        _startReveal();
      }
    }
    if ((widget.interrupted && !oldWidget.interrupted) ||
        (!widget.animate && oldWidget.animate)) {
      _controller.stop();
      _fromClusters = _clusters.length;
      _visibleClusters = _clusters.length;
    }
  }

  void _onTick() {
    if (!mounted) return;
    final next = _fromClusters +
        ((_clusters.length - _fromClusters) * _controller.value).round();
    if (next != _visibleClusters) {
      setState(() {
        _visibleClusters = next.clamp(0, _clusters.length);
      });
    }
  }

  void _startReveal() {
    final remaining = _clusters.length - _fromClusters;
    if (remaining <= 0) return;
    // VSync-driven reveal with bounded duration (80–380ms) for smooth catch-up.
    _controller.duration = Duration(
      milliseconds: (remaining * 16).clamp(80, 380),
    );
    _controller.forward(from: 0);
  }

  void _revealNow() {
    if (_visibleClusters >= _clusters.length) return;
    _controller.stop();
    setState(() {
      _fromClusters = _clusters.length;
      _visibleClusters = _clusters.length;
    });
  }

  @override
  void dispose() {
    _controller.removeListener(_onTick);
    _controller.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final shown = _visibleClusters >= _clusters.length
        ? widget.text
        : _clusters.take(_visibleClusters).join();
    final isAnimating = _visibleClusters < _clusters.length;
    final showCursor = widget.partial || isAnimating;
    return GestureDetector(
      behavior: HitTestBehavior.translucent,
      onTap: isAnimating ? _revealNow : null,
      child: Text(
        showCursor ? '$shown ▍' : shown,
        style: widget.style,
      ),
    );
  }
}

class _TypingIndicatorBubble extends StatefulWidget {
  const _TypingIndicatorBubble();

  @override
  State<_TypingIndicatorBubble> createState() => _TypingIndicatorBubbleState();
}

class _TypingIndicatorBubbleState extends State<_TypingIndicatorBubble>
    with SingleTickerProviderStateMixin {
  late final AnimationController _controller = AnimationController(
    vsync: this,
    duration: const Duration(milliseconds: 1100),
  )..repeat();

  @override
  void dispose() {
    _controller.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final colors = context.nemoColors;
    final isDark = Theme.of(context).brightness == Brightness.dark;
    return Row(
      mainAxisAlignment: MainAxisAlignment.start,
      crossAxisAlignment: CrossAxisAlignment.end,
      children: [
        const SizedBox(width: 28, child: _NemoAvatar(size: 26)),
        const SizedBox(width: 6),
        Container(
          key: const Key('nemo_typing_indicator'),
          padding: const EdgeInsets.symmetric(horizontal: 14, vertical: 12),
          decoration: BoxDecoration(
            color: isDark ? colors.surface : const Color(0xFFE9E9EB),
            borderRadius: const BorderRadius.only(
              topLeft: Radius.circular(18),
              topRight: Radius.circular(18),
              bottomLeft: Radius.circular(4),
              bottomRight: Radius.circular(18),
            ),
          ),
          child: AnimatedBuilder(
            animation: _controller,
            builder: (_, __) {
              return Row(
                mainAxisSize: MainAxisSize.min,
                children: List.generate(3, (i) {
                  final phase = (_controller.value + i * 0.22) % 1.0;
                  final opacity = 0.35 +
                      0.65 * (phase < 0.5 ? phase * 2 : (1 - phase) * 2);
                  return Container(
                    width: 7,
                    height: 7,
                    margin: EdgeInsets.only(right: i < 2 ? 4 : 0),
                    decoration: BoxDecoration(
                      color: colors.textSecondary.withValues(alpha: opacity),
                      shape: BoxShape.circle,
                    ),
                  );
                }),
              );
            },
          ),
        ),
      ],
    );
  }
}

class _MessageBubbleRow extends StatelessWidget {
  const _MessageBubbleRow({
    super.key,
    required this.message,
    required this.isLastInGroup,
    required this.animateReveal,
    required this.onCopy,
  });

  final VoiceTranscriptMessage message;
  final bool isLastInGroup;
  final bool animateReveal;
  final VoidCallback onCopy;

  static const Color _imessageBlue = Color(0xFF007AFF);
  static const Color _imessageGrayLight = Color(0xFFE9E9EB);

  @override
  Widget build(BuildContext context) {
    final colors = context.nemoColors;
    final isDark = Theme.of(context).brightness == Brightness.dark;
    final isUser = message.isUser;
    final maxBubbleWidth = MediaQuery.sizeOf(context).width * 0.74;

    final radius = BorderRadius.only(
      topLeft: const Radius.circular(18),
      topRight: const Radius.circular(18),
      bottomLeft: Radius.circular(!isUser && isLastInGroup ? 4 : 18),
      bottomRight: Radius.circular(isUser && isLastInGroup ? 4 : 18),
    );

    final textStyle = TextStyle(
      fontSize: 15.5,
      height: 1.34,
      color: isUser ? Colors.white : colors.textPrimary,
    );

    final bubble = GestureDetector(
      onLongPress: onCopy,
      child: Container(
        constraints: BoxConstraints(maxWidth: maxBubbleWidth),
        padding: const EdgeInsets.symmetric(horizontal: 14, vertical: 9),
        decoration: BoxDecoration(
          color: isUser
              ? _imessageBlue
              : (isDark ? colors.surface : _imessageGrayLight),
          borderRadius: radius,
        ),
        child: isUser
            ? Text(message.text, style: textStyle)
            : _StreamingBubbleText(
                text: message.text,
                partial: message.partial,
                interrupted: message.interrupted,
                animate: animateReveal,
                style: textStyle,
              ),
      ),
    );

    final column = Column(
      crossAxisAlignment:
          isUser ? CrossAxisAlignment.end : CrossAxisAlignment.start,
      children: [
        bubble,
        if (message.partial)
          Padding(
            padding: const EdgeInsets.only(top: 3, left: 6, right: 6),
            child: Text(
              'Đang nói…',
              style: TextStyle(
                fontSize: 11,
                fontStyle: FontStyle.italic,
                color: colors.accentText,
              ),
            ),
          )
        else if (message.interrupted)
          Padding(
            padding: const EdgeInsets.only(top: 3, left: 6, right: 6),
            child: Text(
              'Đã ngắt lời',
              style: TextStyle(
                fontSize: 11,
                fontStyle: FontStyle.italic,
                color: colors.textSecondary,
              ),
            ),
          ),
      ],
    );

    if (isUser) {
      return Row(
        mainAxisAlignment: MainAxisAlignment.end,
        crossAxisAlignment: CrossAxisAlignment.end,
        children: [column],
      );
    }

    return Row(
      mainAxisAlignment: MainAxisAlignment.start,
      crossAxisAlignment: CrossAxisAlignment.end,
      children: [
        SizedBox(
          width: 28,
          child: isLastInGroup
              ? const _NemoAvatar(size: 26)
              : const SizedBox.shrink(),
        ),
        const SizedBox(width: 6),
        column,
      ],
    );
  }
}

class _NemoAvatar extends StatelessWidget {
  const _NemoAvatar({required this.size});

  final double size;

  @override
  Widget build(BuildContext context) {
    final eyeW = size * 0.16;
    final eyeH = size * 0.28;
    return Container(
      width: size,
      height: size,
      decoration: const BoxDecoration(
        color: Color(0xFF0B0B0E),
        shape: BoxShape.circle,
      ),
      child: Row(
        mainAxisAlignment: MainAxisAlignment.center,
        children: [
          Container(
            width: eyeW,
            height: eyeH,
            decoration: BoxDecoration(
              color: const Color(0xFF35DCFF),
              borderRadius: BorderRadius.circular(eyeW),
              boxShadow: const [
                BoxShadow(color: Color(0x8000A8E8), blurRadius: 4),
              ],
            ),
          ),
          SizedBox(width: size * 0.14),
          Container(
            width: eyeW,
            height: eyeH,
            decoration: BoxDecoration(
              color: const Color(0xFF35DCFF),
              borderRadius: BorderRadius.circular(eyeW),
              boxShadow: const [
                BoxShadow(color: Color(0x8000A8E8), blurRadius: 4),
              ],
            ),
          ),
        ],
      ),
    );
  }
}

class _EmptyChatState extends StatelessWidget {
  const _EmptyChatState({
    required this.title,
    required this.subtitle,
  });

  final String title;
  final String subtitle;

  @override
  Widget build(BuildContext context) {
    final colors = context.nemoColors;
    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: 32, vertical: 24),
      child: Column(
        mainAxisSize: MainAxisSize.min,
        children: [
          const _NemoAvatar(size: 64),
          const SizedBox(height: 16),
          Text(
            title,
            textAlign: TextAlign.center,
            style: TextStyle(
              fontSize: 17,
              fontWeight: FontWeight.w700,
              color: colors.textPrimary,
            ),
          ),
          const SizedBox(height: 8),
          Text(
            subtitle,
            textAlign: TextAlign.center,
            style: TextStyle(
              fontSize: 14,
              height: 1.4,
              color: colors.textSecondary,
            ),
          ),
        ],
      ),
    );
  }
}
