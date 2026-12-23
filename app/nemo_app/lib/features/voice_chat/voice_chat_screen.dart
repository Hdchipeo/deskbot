import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/models/nemo_models.dart';
import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';

/// iMessage / Apple Messages style view displaying live voice transcripts
/// synced between the active Deskbot Nemo robot and its owner.
class VoiceChatScreen extends ConsumerStatefulWidget {
  const VoiceChatScreen({super.key});

  @override
  ConsumerState<VoiceChatScreen> createState() => _VoiceChatScreenState();
}

class _VoiceChatScreenState extends ConsumerState<VoiceChatScreen> {
  final ScrollController _scrollController = ScrollController();
  String? _loadedDeviceId;
  int _lastMsgCount = 0;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addPostFrameCallback((_) => _ensureLoaded());
  }

  @override
  void dispose() {
    _scrollController.dispose();
    super.dispose();
  }

  void _ensureLoaded() {
    if (!mounted) return;
    final activeId = ref.read(deviceControllerProvider).activeDeviceId;
    if (activeId != null && activeId.isNotEmpty && activeId != _loadedDeviceId) {
      _loadedDeviceId = activeId;
      ref.read(voiceChatControllerProvider.notifier).loadInitial();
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

    if (chatState.messages.length > _lastMsgCount) {
      final firstFill = _lastMsgCount == 0;
      _lastMsgCount = chatState.messages.length;
      _scrollToBottom(animated: !firstFill);
    } else if (chatState.messages.length != _lastMsgCount) {
      _lastMsgCount = chatState.messages.length;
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
            : 'Ngoại tuyến — chỉ xem lịch sử');

    return Column(
      children: [
        // Authentic iMessage-style contact header
        Container(
          padding: const EdgeInsets.symmetric(horizontal: 14, vertical: 10),
          decoration: const BoxDecoration(
            color: Color(0xF8FFFFFF),
            border: Border(bottom: BorderSide(color: NemoTheme.border, width: 0.7)),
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
                onPressed:
                    chatState.messages.isEmpty || chatState.clearing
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
            child: activeId == null || activeId.isEmpty
                ? const _EmptyChatState(
                    title: 'Chưa chọn robot Deskbot',
                    subtitle: 'Hãy ghép nối hoặc chọn một thiết bị để xem hội thoại thoại trực tiếp.',
                  )
                : chatState.loading && chatState.messages.isEmpty
                    ? const Center(child: CircularProgressIndicator())
                    : chatState.messages.isEmpty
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
                                      'Gọi "Nemo" trên robot và trò chuyện — văn bản thoại của bạn và Nemo sẽ xuất hiện trực tiếp tại đây.',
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
                                  (chatState.hasMore ? 1 : 0),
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
                                                duration:
                                                    Duration(seconds: 2),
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

        // Read-only live sync footer bar
        Container(
          width: double.infinity,
          padding: const EdgeInsets.symmetric(horizontal: 14, vertical: 10),
          decoration: const BoxDecoration(
            color: Color(0xFFF7F7FA),
            border: Border(top: BorderSide(color: NemoTheme.border, width: 0.7)),
          ),
          child: const Row(
            children: [
              Icon(
                CupertinoIcons.mic_fill,
                size: 16,
                color: NemoTheme.accent,
              ),
              SizedBox(width: 8),
              Expanded(
                child: Text(
                  'Văn bản hội thoại với Nemo tự động đồng bộ trực tiếp tại đây.',
                  style: TextStyle(
                    fontSize: 12.5,
                    color: NemoTheme.inkMuted,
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
          message.text,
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
        if (message.interrupted)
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
