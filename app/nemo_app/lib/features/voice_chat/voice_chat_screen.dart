import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/models/nemo_models.dart';
import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';

/// iMessage / Apple Messages style view displaying live voice transcripts
/// synced between the active Deskbot Nemo robot and its owner, plus interactive
/// text chat with Nemo powered by Workers AI.
class VoiceChatScreen extends ConsumerStatefulWidget {
  const VoiceChatScreen({super.key});

  @override
  ConsumerState<VoiceChatScreen> createState() => _VoiceChatScreenState();
}

class _VoiceChatScreenState extends ConsumerState<VoiceChatScreen> {
  final ScrollController _scrollController = ScrollController();
  final TextEditingController _inputController = TextEditingController();
  final FocusNode _inputFocus = FocusNode();
  String? _loadedDeviceId;
  int _lastMsgCount = 0;
  String _lastTailSignature = '';
  bool _lastSending = false;
  bool _hasDraft = false;

  @override
  void initState() {
    super.initState();
    _inputController.addListener(() {
      final next = _inputController.text.trim().isNotEmpty;
      if (next != _hasDraft && mounted) {
        setState(() => _hasDraft = next);
      }
    });
    WidgetsBinding.instance.addPostFrameCallback((_) => _ensureLoaded());
  }

  @override
  void dispose() {
    _scrollController.dispose();
    _inputController.dispose();
    _inputFocus.dispose();
    super.dispose();
  }

  void _ensureLoaded() {
    if (!mounted) return;
    final activeId = ref.read(deviceControllerProvider).activeDeviceId;
    if (activeId != null && activeId.isNotEmpty && activeId != _loadedDeviceId) {
      _loadedDeviceId = activeId;
      ref.read(voiceChatControllerProvider.notifier).ensureLoaded();
    }
  }

  void _scrollToBottom({bool animated = true}) {
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (!mounted || !_scrollController.hasClients) return;
      final target = _scrollController.position.maxScrollExtent;
      if (animated) {
        _scrollController.animateTo(
          target,
          duration: const Duration(milliseconds: 220),
          curve: Curves.easeOutCubic,
        );
      } else {
        _scrollController.jumpTo(target);
      }
    });
  }

  Future<void> _handleSend() async {
    final text = _inputController.text.trim();
    if (text.isEmpty) return;
    final chatState = ref.read(voiceChatControllerProvider);
    if (chatState.sending) return;
    _inputController.clear();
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
    if (index == 0) return true;
    final prev = messages[index - 1].createdAt;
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
    final devState = ref.watch(deviceControllerProvider);
    final chatState = ref.watch(voiceChatControllerProvider);
    final activeId = devState.activeDeviceId;

    if (activeId != _loadedDeviceId) {
      WidgetsBinding.instance.addPostFrameCallback((_) => _ensureLoaded());
    }

    final tailSig = chatState.messages.isEmpty
        ? ''
        : '${chatState.messages.last.id}:${chatState.messages.last.text.length}';
    final nearBottom = !_scrollController.hasClients ||
        (_scrollController.position.maxScrollExtent -
                _scrollController.position.pixels) <
            140;
    if (chatState.messages.length > _lastMsgCount ||
        (tailSig != _lastTailSignature && nearBottom) ||
        (chatState.sending && !_lastSending)) {
      final firstFill = _lastMsgCount == 0 && !chatState.sending;
      _lastMsgCount = chatState.messages.length;
      _lastTailSignature = tailSig;
      _lastSending = chatState.sending;
      _scrollToBottom(animated: !firstFill);
    } else {
      _lastMsgCount = chatState.messages.length;
      _lastTailSignature = tailSig;
      _lastSending = chatState.sending;
    }

    final deviceName = devState.activeDevice?.name ?? 'Nemo';
    final syncColor = devState.ready
        ? NemoTheme.good
        : (devState.wsState.name == 'connected'
            ? NemoTheme.accent
            : const Color(0xFF8E8E93));
    final syncLabel = devState.ready
        ? 'Đang đồng bộ trực tiếp'
        : (devState.wsState.name == 'connected'
            ? 'Đồng bộ đám mây'
            : 'Ngoại tuyến — vẫn chat được với Nemo');

    final canCompose = activeId != null && activeId.isNotEmpty;
    final canSend = canCompose && _hasDraft && !chatState.sending;

    return Column(
      children: [
        // Authentic iMessage-style contact header
        Container(
          padding: const EdgeInsets.symmetric(horizontal: 14, vertical: 10),
          decoration: const BoxDecoration(
            color: Color(0xF8FFFFFF),
            border:
                Border(bottom: BorderSide(color: NemoTheme.border, width: 0.7)),
          ),
          child: Row(
            children: [
              const _NemoAvatar(size: 38),
              const SizedBox(width: 10),
              Expanded(
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Text(
                      deviceName,
                      maxLines: 1,
                      overflow: TextOverflow.ellipsis,
                      style: const TextStyle(
                        fontSize: 16,
                        fontWeight: FontWeight.w700,
                        color: NemoTheme.ink,
                      ),
                    ),
                    const SizedBox(height: 1),
                    Row(
                      children: [
                        Container(
                          width: 7,
                          height: 7,
                          decoration: BoxDecoration(
                            color: syncColor,
                            shape: BoxShape.circle,
                          ),
                        ),
                        const SizedBox(width: 5),
                        Flexible(
                          child: Text(
                            syncLabel,
                            maxLines: 1,
                            overflow: TextOverflow.ellipsis,
                            style: const TextStyle(
                              fontSize: 12,
                              color: NemoTheme.inkMuted,
                            ),
                          ),
                        ),
                      ],
                    ),
                  ],
                ),
              ),
              IconButton(
                tooltip: 'Làm mới hội thoại',
                onPressed: chatState.loading
                    ? null
                    : () => ref
                        .read(voiceChatControllerProvider.notifier)
                        .loadInitial(),
                icon: const Icon(CupertinoIcons.refresh, size: 20),
              ),
              IconButton(
                tooltip: 'Xóa lịch sử thoại',
                onPressed: chatState.messages.isEmpty || chatState.clearing
                    ? null
                    : _confirmClear,
                icon: const Icon(
                  CupertinoIcons.trash,
                  size: 20,
                  color: NemoTheme.inkMuted,
                ),
              ),
            ],
          ),
        ),

        // Messages area
        Expanded(
          child: Container(
            color: Colors.white,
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
                              physics: const AlwaysScrollableScrollPhysics(),
                              children: [
                                if (chatState.error != null)
                                  Padding(
                                    padding: const EdgeInsets.all(16),
                                    child: Text(
                                      chatState.error!,
                                      textAlign: TextAlign.center,
                                      style: const TextStyle(
                                          color: NemoTheme.danger),
                                    ),
                                  ),
                                const SizedBox(height: 80),
                                const _EmptyChatState(
                                  title: 'Chưa có cuộc trò chuyện nào',
                                  subtitle:
                                      'Gọi "Nemo" trên robot hoặc gõ tin nhắn ngay bên dưới để trò chuyện trực tiếp.',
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
                              physics: const AlwaysScrollableScrollPhysics(),
                              padding: const EdgeInsets.fromLTRB(12, 12, 12, 16),
                              itemCount: chatState.messages.length +
                                  (chatState.hasMore ? 1 : 0) +
                                  (chatState.sending ? 1 : 0),
                              itemBuilder: (context, rawIndex) {
                                if (chatState.hasMore && rawIndex == 0) {
                                  return Padding(
                                    padding: const EdgeInsets.only(bottom: 10),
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
                                    padding: EdgeInsets.only(top: 4, bottom: 6),
                                    child: _TypingIndicatorBubble(),
                                  );
                                }
                                final msg = chatState.messages[index];
                                final isFirstInGroup = index == 0 ||
                                    chatState.messages[index - 1].role !=
                                        msg.role ||
                                    _needsDivider(chatState.messages, index);
                                final isLastInGroup =
                                    index == chatState.messages.length - 1 ||
                                        chatState.messages[index + 1].role !=
                                            msg.role ||
                                        _needsDivider(
                                            chatState.messages, index + 1);
                                final showDivider =
                                    _needsDivider(chatState.messages, index);

                                return Column(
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
                                          style: const TextStyle(
                                            fontSize: 11.5,
                                            fontWeight: FontWeight.w500,
                                            color: Color(0xFF8E8E93),
                                          ),
                                        ),
                                      ),
                                    Padding(
                                      padding: EdgeInsets.only(
                                        top: isFirstInGroup ? 4 : 2,
                                        bottom: isLastInGroup ? 6 : 2,
                                      ),
                                      child: _MessageBubbleRow(
                                        message: msg,
                                        isLastInGroup: isLastInGroup,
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
                                    ),
                                  ],
                                );
                              },
                            ),
                          ),
          ),
        ),

        // Interactive iMessage composer bar
        Container(
          width: double.infinity,
          padding: const EdgeInsets.fromLTRB(10, 8, 10, 8),
          decoration: const BoxDecoration(
            color: Color(0xFFF7F7FA),
            border:
                Border(top: BorderSide(color: NemoTheme.border, width: 0.7)),
          ),
          child: Row(
            crossAxisAlignment: CrossAxisAlignment.end,
            children: [
              if (devState.ready)
                IconButton(
                  tooltip: 'Hiện câu trả lời trên màn hình Nemo',
                  visualDensity: VisualDensity.compact,
                  onPressed: () => ref
                      .read(voiceChatControllerProvider.notifier)
                      .toggleShowOnRobot(),
                  icon: Icon(
                    chatState.showOnRobot
                        ? CupertinoIcons.tv_fill
                        : CupertinoIcons.tv,
                    size: 21,
                    color: chatState.showOnRobot
                        ? NemoTheme.accent
                        : const Color(0xFF8E8E93),
                  ),
                ),
              Expanded(
                child: Container(
                  decoration: BoxDecoration(
                    color: Colors.white,
                    borderRadius: BorderRadius.circular(22),
                    border: Border.all(color: NemoTheme.border, width: 0.9),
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
                    decoration: const InputDecoration(
                      hintText: 'Nhắn tin với Nemo…',
                      hintStyle: TextStyle(color: Color(0xFF8E8E93)),
                      counterText: '',
                      isDense: true,
                      border: InputBorder.none,
                      contentPadding:
                          EdgeInsets.symmetric(horizontal: 14, vertical: 9),
                    ),
                    style: const TextStyle(fontSize: 15, color: NemoTheme.ink),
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
                            : const Color(0xFFD1D1D6),
                        shape: BoxShape.circle,
                      ),
                      child: const Icon(
                        CupertinoIcons.arrow_up,
                        size: 18,
                        color: Colors.white,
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
    return Row(
      mainAxisAlignment: MainAxisAlignment.start,
      crossAxisAlignment: CrossAxisAlignment.end,
      children: [
        const SizedBox(width: 28, child: _NemoAvatar(size: 26)),
        const SizedBox(width: 6),
        Container(
          key: const Key('nemo_typing_indicator'),
          padding: const EdgeInsets.symmetric(horizontal: 14, vertical: 12),
          decoration: const BoxDecoration(
            color: Color(0xFFE9E9EB),
            borderRadius: BorderRadius.only(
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
                  final opacity = 0.35 + 0.65 * (phase < 0.5 ? phase * 2 : (1 - phase) * 2);
                  return Container(
                    width: 7,
                    height: 7,
                    margin: EdgeInsets.only(right: i < 2 ? 4 : 0),
                    decoration: BoxDecoration(
                      color: const Color(0xFF8E8E93).withValues(alpha: opacity),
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
    required this.message,
    required this.isLastInGroup,
    required this.onCopy,
  });

  final VoiceTranscriptMessage message;
  final bool isLastInGroup;
  final VoidCallback onCopy;

  static const Color _imessageBlue = Color(0xFF007AFF);
  static const Color _imessageGray = Color(0xFFE9E9EB);

  @override
  Widget build(BuildContext context) {
    final isUser = message.isUser;
    final maxBubbleWidth = MediaQuery.sizeOf(context).width * 0.74;

    final radius = BorderRadius.only(
      topLeft: const Radius.circular(18),
      topRight: const Radius.circular(18),
      bottomLeft: Radius.circular(!isUser && isLastInGroup ? 4 : 18),
      bottomRight: Radius.circular(isUser && isLastInGroup ? 4 : 18),
    );

    final bubble = GestureDetector(
      onLongPress: onCopy,
      child: Container(
        constraints: BoxConstraints(maxWidth: maxBubbleWidth),
        padding: const EdgeInsets.symmetric(horizontal: 14, vertical: 9),
        decoration: BoxDecoration(
          color: isUser ? _imessageBlue : _imessageGray,
          borderRadius: radius,
        ),
        child: Text(
          message.partial ? '${message.text} ▍' : message.text,
          style: TextStyle(
            fontSize: 15.5,
            height: 1.32,
            color: isUser ? Colors.white : NemoTheme.ink,
          ),
        ),
      ),
    );

    final column = Column(
      crossAxisAlignment:
          isUser ? CrossAxisAlignment.end : CrossAxisAlignment.start,
      children: [
        bubble,
        if (message.partial)
          const Padding(
            padding: EdgeInsets.only(top: 3, left: 6, right: 6),
            child: Text(
              'Đang nói…',
              style: TextStyle(
                fontSize: 11,
                fontStyle: FontStyle.italic,
                color: NemoTheme.accent,
              ),
            ),
          )
        else if (message.interrupted)
          const Padding(
            padding: EdgeInsets.only(top: 3, left: 6, right: 6),
            child: Text(
              'Đã ngắt lời',
              style: TextStyle(
                fontSize: 11,
                fontStyle: FontStyle.italic,
                color: Color(0xFF8E8E93),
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
            style: const TextStyle(
              fontSize: 17,
              fontWeight: FontWeight.w700,
              color: NemoTheme.ink,
            ),
          ),
          const SizedBox(height: 8),
          Text(
            subtitle,
            textAlign: TextAlign.center,
            style: const TextStyle(
              fontSize: 14,
              height: 1.4,
              color: NemoTheme.inkMuted,
            ),
          ),
        ],
      ),
    );
  }
}
