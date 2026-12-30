import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/media/deskbot_media.dart';
import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';
import '../dashboard/nemo_home_widgets.dart';
import 'quick_start_controller.dart';
import 'quick_start_illustration.dart';

const _compactTarget = Size(48, 48);
const _steps = QuickStartStep.values;
const _stepTitles = {
  QuickStartStep.paired: 'Kết nối robot',
  QuickStartStep.wifi: 'Kết nối Wi-Fi',
  QuickStartStep.conversation: 'Hội thoại đầu tiên',
  QuickStartStep.voice: 'Nemo nghe giọng bạn',
  QuickStartStep.explored: 'Tương tác với Nemo',
};

class QuickStartSection extends ConsumerStatefulWidget {
  const QuickStartSection({super.key, this.scope, required this.hasDevices});

  final QuickStartScope? scope;
  final bool hasDevices;

  @override
  ConsumerState<QuickStartSection> createState() => _QuickStartSectionState();
}

class _QuickStartSectionState extends ConsumerState<QuickStartSection>
    with AutomaticKeepAliveClientMixin {
  @override
  bool get wantKeepAlive => true;

  Future<void> _open(
    QuickStartProgress? progress, {
    QuickStartStep? initialStep,
    QuickStartGesture initialGesture = QuickStartGesture.voice,
  }) async {
    final scope = widget.scope;
    final reducedMotion = MediaQuery.disableAnimationsOf(context);
    final panel = _GuidePanel(
      scope: scope,
      hasDevices: widget.hasDevices,
      initialStep: initialStep ??
          _steps.firstWhere(
            (step) => progress?.completed.contains(step) != true,
            orElse: () => QuickStartStep.explored,
          ),
      initialGesture: initialGesture,
    );
    if (MediaQuery.sizeOf(context).width < 600) {
      await showModalBottomSheet<void>(
        context: context,
        isScrollControlled: true,
        useSafeArea: true,
        showDragHandle: true,
        constraints:
            BoxConstraints(maxHeight: MediaQuery.sizeOf(context).height * 0.93),
        sheetAnimationStyle: reducedMotion ? AnimationStyle.noAnimation : null,
        builder: (_) => panel,
      );
    } else {
      await showDialog<void>(
        context: context,
        animationStyle: reducedMotion ? AnimationStyle.noAnimation : null,
        builder: (_) => Dialog(
          insetPadding: const EdgeInsets.all(16),
          constraints: const BoxConstraints(maxWidth: 460),
          child: panel,
        ),
      );
    }
    if (!mounted || scope == null || scope != widget.scope) return;
    final provider = quickStartProvider(scope);
    if (ref.exists(provider) && _trialActive(ref.read(provider).trial)) {
      ref.read(provider.notifier).cancelTrial();
    }
  }

  Widget _buildHeader(
    BuildContext context, {
    required QuickStartState? state,
    required QuickStartController? controller,
    required QuickStartProgress? progress,
    required int? count,
  }) {
    final c = context.nemoColors;
    final textTheme = Theme.of(context).textTheme;
    final scope = widget.scope;
    final readOnlyGuide = scope == null || state?.unavailable == true;
    final hidden = !readOnlyGuide && progress?.hidden == true;
    final complete = !readOnlyGuide && count == _steps.length;
    final syncUnknown = !readOnlyGuide && progress == null && state?.error == true;

    final Widget badge = readOnlyGuide
        ? const _ProgressBadge(
            label: 'Hướng dẫn',
            semantic: 'Chế độ hướng dẫn chỉ đọc',
          )
        : syncUnknown
            ? const _ProgressBadge(
                label: 'Chưa đồng bộ',
                semantic: 'Chưa đồng bộ tiến độ',
              )
            : complete
                ? _ProgressBadge(
                    label: 'Đã xong $count/${_steps.length}',
                    semantic:
                        'Đã hoàn thành $count trên ${_steps.length} bước',
                    complete: true,
                  )
                : _ProgressBadge(count: count);

    final VoidCallback? ctaPressed = readOnlyGuide
        ? () => _open(null)
        : hidden
            ? (state?.saving == true ? null : () => controller?.setHidden(false))
            : (progress == null
                ? (state?.error == true ? controller?.refresh : null)
                : () => _open(progress));
    final String ctaLabel = readOnlyGuide
        ? 'Xem hướng dẫn'
        : hidden
            ? 'Mở lại'
            : (syncUnknown
                ? 'Tải lại'
                : (complete ? 'Khám phá lại' : 'Tiếp tục'));

    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        Wrap(
          spacing: 12,
          runSpacing: 8,
          alignment: WrapAlignment.spaceBetween,
          crossAxisAlignment: WrapCrossAlignment.center,
          children: [
            Semantics(
              header: true,
              child: Text(
                'Khám phá Nemo',
                style: textTheme.titleMedium,
              ),
            ),
            Wrap(
              spacing: 8,
              runSpacing: 8,
              crossAxisAlignment: WrapCrossAlignment.center,
              children: [
                if (!hidden) badge,
                TextButton(
                  style: TextButton.styleFrom(
                    minimumSize: _compactTarget,
                    padding: const EdgeInsets.symmetric(horizontal: 12),
                    backgroundColor: complete || hidden ? c.subtleSurface : c.accentWash,
                    foregroundColor: complete || hidden ? c.textPrimary : c.accentText,
                    shape: RoundedRectangleBorder(
                      borderRadius: BorderRadius.circular(999),
                    ),
                  ),
                  onPressed: ctaPressed,
                  child: Text(
                    ctaLabel,
                    style: const TextStyle(fontWeight: FontWeight.w600),
                  ),
                ),
              ],
            ),
          ],
        ),
        if (hidden)
          Padding(
            padding: const EdgeInsets.only(top: 6),
            child: Text(
              'Hướng dẫn nhanh đang tạm ẩn. Bạn vẫn có thể khám phá từng mục bên dưới.',
              style: textTheme.bodySmall,
            ),
          ),
        if (!readOnlyGuide && !hidden && count != null && !complete) ...[
          const SizedBox(height: 10),
          ClipRRect(
            borderRadius: BorderRadius.circular(999),
            child: LinearProgressIndicator(
              value: count / _steps.length,
              minHeight: 5,
              backgroundColor: c.border,
              color: c.accent,
            ),
          ),
        ],
        if (!readOnlyGuide && state?.error == true)
          Padding(
            padding: const EdgeInsets.only(top: 8),
            child: Semantics(
              liveRegion: true,
              child: Text(
                'Chưa đồng bộ được. Hãy thử lại.',
                style: textTheme.bodySmall?.copyWith(color: c.textSecondary),
              ),
            ),
          ),
      ],
    );
  }

  Widget _buildCardGrid(
    BuildContext context, {
    required QuickStartState? state,
    required QuickStartProgress? progress,
  }) {
    final readOnlyGuide = widget.scope == null || state?.unavailable == true;
    final steps = readOnlyGuide
        ? const <QuickStartStep>{}
        : (progress?.completed ?? const <QuickStartStep>{});
    final canTalkTrial =
        !readOnlyGuide && state?.online == true && progress?.deskbot == true;
    final needsSetup = !widget.hasDevices ||
        (!readOnlyGuide &&
            progress != null &&
            (!steps.contains(QuickStartStep.paired) ||
                !steps.contains(QuickStartStep.wifi)));

    final cards = <Widget>[
      NemoDiscoveryCard(
        key: const ValueKey('discover-conversation'),
        title: 'Trò chuyện',
        actionLabel: canTalkTrial ? 'Thử gọi Nemo' : 'Xem cách làm',
        completed: steps.contains(QuickStartStep.conversation) &&
            steps.contains(QuickStartStep.voice),
        visual: const NemoDiscoveryArtwork(kind: DiscoveryArtKind.conversation),
        onTap: () => _open(
          progress,
          initialStep: QuickStartStep.conversation,
          initialGesture: QuickStartGesture.voice,
        ),
      ),
      NemoDiscoveryCard(
        key: const ValueKey('discover-interaction'),
        title: 'Tương tác',
        actionLabel: 'Xem cách làm',
        completed: steps.contains(QuickStartStep.explored),
        visual: const NemoDiscoveryArtwork(kind: DiscoveryArtKind.interaction),
        onTap: () => _open(
          progress,
          initialStep: QuickStartStep.explored,
          initialGesture: QuickStartGesture.tap,
        ),
      ),
      NemoDiscoveryCard(
        key: const ValueKey('discover-expressions'),
        title: 'Biểu cảm',
        actionLabel: 'Chọn kịch bản',
        visual: Image.asset(
          DeskbotMedia.musicPhoto,
          fit: BoxFit.cover,
          alignment: const Alignment(0, 0.05),
        ),
        onTap: () => ref.read(shellTabIndexProvider.notifier).state = 1,
      ),
      NemoDiscoveryCard(
        key: const ValueKey('discover-voice'),
        title: 'Giọng & tính cách',
        actionLabel: 'Mở Giọng Nemo',
        visual: const NemoDiscoveryArtwork(kind: DiscoveryArtKind.voice),
        onTap: () => ref.read(shellTabIndexProvider.notifier).state = 2,
      ),
      if (needsSetup)
        NemoDiscoveryCard(
          key: const ValueKey('discover-setup'),
          title: 'Làm quen & kết nối',
          actionLabel: 'Tiếp tục kết nối',
          completed: steps.contains(QuickStartStep.paired) &&
              steps.contains(QuickStartStep.wifi),
          visual: Image.asset(
            DeskbotMedia.companionPhoto,
            fit: BoxFit.cover,
            alignment: const Alignment(0, -0.1),
          ),
          onTap: () => _open(
            progress,
            initialStep: steps.contains(QuickStartStep.paired)
                ? QuickStartStep.wifi
                : QuickStartStep.paired,
          ),
        ),
    ];

    return LayoutBuilder(
      builder: (context, constraints) {
        final textScale = MediaQuery.textScalerOf(context).scale(14) / 14;
        final singleColumn = constraints.maxWidth < 310 || textScale >= 1.6;
        if (singleColumn) {
          return Column(
            crossAxisAlignment: CrossAxisAlignment.stretch,
            children: [
              for (var i = 0; i < cards.length; i++) ...[
                if (i > 0) const SizedBox(height: 12),
                cards[i],
              ],
            ],
          );
        }
        final rows = <Widget>[];
        for (var i = 0; i < cards.length; i += 2) {
          final hasSecond = i + 1 < cards.length;
          if (i > 0) rows.add(const SizedBox(height: 12));
          rows.add(
            IntrinsicHeight(
              child: Row(
                crossAxisAlignment: CrossAxisAlignment.stretch,
                children: [
                  Expanded(child: cards[i]),
                  const SizedBox(width: 12),
                  Expanded(
                    child: hasSecond ? cards[i + 1] : const SizedBox.shrink(),
                  ),
                ],
              ),
            ),
          );
        }
        return Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: rows,
        );
      },
    );
  }

  @override
  Widget build(BuildContext context) {
    super.build(context);
    final scope = widget.scope;
    final state = scope == null ? null : ref.watch(quickStartProvider(scope));
    final controller =
        scope == null ? null : ref.read(quickStartProvider(scope).notifier);
    final progress = state?.progress;
    final count = progress?.completed.length;

    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        _buildHeader(
          context,
          state: state,
          controller: controller,
          progress: progress,
          count: count,
        ),
        const SizedBox(height: 12),
        _buildCardGrid(context, state: state, progress: progress),
      ],
    );
  }
}

bool _trialActive(TrialStatus trial) =>
    trial == TrialStatus.starting || trial == TrialStatus.listening;

class _ProgressBadge extends StatelessWidget {
  const _ProgressBadge({
    this.count,
    this.label,
    this.semantic,
    this.complete = false,
  });

  final int? count;
  final String? label;
  final String? semantic;
  final bool complete;

  @override
  Widget build(BuildContext context) {
    final c = context.nemoColors;
    final display = label ??
        (count == null ? '–/${_steps.length}' : '$count/${_steps.length}');
    final accessible = semantic ??
        (count == null
            ? 'Chưa có tiến độ'
            : 'Đã xong $count trên ${_steps.length} bước');

    return Semantics(
      label: accessible,
      excludeSemantics: true,
      child: DecoratedBox(
        decoration: BoxDecoration(
          color: complete ? c.successWash : c.subtleSurface,
          borderRadius: BorderRadius.circular(999),
          border: Border.all(
            color: complete ? c.success.withValues(alpha: 0.3) : c.border,
          ),
        ),
        child: Padding(
          padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 5),
          child: Row(
            mainAxisSize: MainAxisSize.min,
            children: [
              if (complete) ...[
                Icon(Icons.check_circle_rounded, size: 14, color: c.successInk),
                const SizedBox(width: 4),
              ],
              Text(
                display,
                style: Theme.of(context).textTheme.labelMedium?.copyWith(
                      color: complete ? c.successInk : c.textPrimary,
                      fontWeight: FontWeight.w600,
                    ),
                textAlign: TextAlign.center,
              ),
            ],
          ),
        ),
      ),
    );
  }
}

class _GuidePanel extends ConsumerStatefulWidget {
  const _GuidePanel({
    required this.scope,
    required this.hasDevices,
    required this.initialStep,
    this.initialGesture = QuickStartGesture.voice,
  });

  final QuickStartScope? scope;
  final bool hasDevices;
  final QuickStartStep initialStep;
  final QuickStartGesture initialGesture;

  @override
  ConsumerState<_GuidePanel> createState() => _GuidePanelState();
}

class _GuidePanelState extends ConsumerState<_GuidePanel> {
  static const _phrases = ['Chào Nemo!', 'Kể chuyện nhé.', 'Vì sao trời xanh?'];
  late QuickStartStep _step = widget.initialStep;
  late QuickStartGesture _gesture = widget.initialGesture;
  int _sample = 0;
  int _play = 0;
  bool _copied = false;
  bool _copyFailed = false;
  bool _showReaction = false;

  void _cancelTrial() {
    final scope = widget.scope;
    if (scope == null) return;
    final provider = quickStartProvider(scope);
    if (ref.read(provider).trial != TrialStatus.idle) {
      ref.read(provider.notifier).cancelTrial();
    }
  }

  void _stepTo(int index) {
    _cancelTrial();
    setState(() {
      _step = _steps[index];
      _copied = false;
      _copyFailed = false;
      _showReaction = false;
    });
  }

  void _closeIfCurrent() {
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (!mounted) return;
      final route = ModalRoute.of(context);
      if (route == null || !route.isActive) return;
      final navigator = Navigator.of(context);
      if (!route.isCurrent) {
        navigator.popUntil((current) => identical(current, route));
      }
      navigator.pop();
    });
  }

  Future<void> _copy() async {
    final index = _sample;
    var copied = false;
    try {
      await Clipboard.setData(ClipboardData(text: _phrases[index]));
      copied = true;
    } on PlatformException {
      // The phrase can still be selected if the clipboard is unavailable.
    }
    if (mounted && _step == QuickStartStep.conversation && index == _sample) {
      setState(() {
        _copied = copied;
        _copyFailed = !copied;
      });
    }
  }

  @override
  Widget build(BuildContext context) {
    final c = context.nemoColors;
    final scope = widget.scope;
    final provider = scope == null ? null : quickStartProvider(scope);
    final state = provider == null ? null : ref.watch(provider);
    final controller = provider == null ? null : ref.read(provider.notifier);
    final progress = state?.progress;
    final readOnlyGuide = scope == null || state?.unavailable == true;
    final complete =
        !readOnlyGuide && progress?.completed.contains(_step) == true;
    final position = _step.index;
    final gesture =
        _step == QuickStartStep.explored ? _gesture : QuickStartGesture.voice;
    final gestureStep = position >= QuickStartStep.conversation.index;
    // Always display 3D CAD interaction guides (even in read-only or older
    // firmware modes); strictly gate live trial RPCs on verified capability.
    final hasGuide = gestureStep;
    final canTry = !readOnlyGuide &&
        gestureStep &&
        progress?.deskbot == true &&
        gesture == QuickStartGesture.voice &&
        state?.online == true;
    final trial = readOnlyGuide ? TrialStatus.idle : (state?.trial ?? TrialStatus.idle);
    final theme = Theme.of(context);
    if (scope != null && provider != null) {
      ref.listen(provider, (previous, next) {
        if ((next.unavailable && !(previous?.unavailable ?? false)) ||
            next.progress?.hidden == true) {
          _cancelTrial();
          _closeIfCurrent();
        }
      });
      ref.listen(deviceControllerProvider, (_, next) {
        if (next.activeDeviceId != scope.deviceId ||
            (next.activeDevice?.ownershipVersion ?? scope.ownershipVersion) !=
                scope.ownershipVersion) {
          _closeIfCurrent();
        }
      });
      ref.listen(deviceControllerProvider.notifier, (_, next) {
        if (next.userId != scope.userId) _closeIfCurrent();
      });
    }

    final instruction = switch (_step) {
      QuickStartStep.paired => widget.hasDevices
          ? 'Chọn robot của bạn ở đầu màn hình Tổng quan.'
          : 'Mở Ghép nối Deskbot trong menu tùy chọn và nhập mã trên robot.',
      QuickStartStep.wifi =>
        'Chọn Wi-Fi trên màn hình Nemo. Tiến độ cập nhật khi robot kết nối.',
      QuickStartStep.conversation =>
        'Gọi “Nemo”. Khi robot lắng nghe, nói câu mẫu rồi chờ Nemo trả lời.',
      QuickStartStep.voice => 'Ở gần Nemo và nói rõ khi robot đang lắng nghe.',
      QuickStartStep.explored => gesture.instruction,
    };
    return SafeArea(
      top: false,
      child: Padding(
        padding: const EdgeInsets.fromLTRB(16, 4, 16, 8),
        child: Column(
          mainAxisSize: MainAxisSize.min,
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: [
            Row(
              children: [
                Expanded(
                  child: Semantics(
                    header: true,
                    child: Text(
                      _stepTitles[_step]!,
                      style: theme.textTheme.titleLarge,
                    ),
                  ),
                ),
                const SizedBox(width: 8),
                readOnlyGuide
                    ? const _ProgressBadge(
                        label: 'Hướng dẫn',
                        semantic: 'Chế độ hướng dẫn chỉ đọc',
                      )
                    : _ProgressBadge(count: progress?.completed.length),
                if (progress != null && !readOnlyGuide)
                  PopupMenuButton<void>(
                    tooltip: 'Tùy chọn hướng dẫn',
                    icon: const Icon(Icons.more_horiz),
                    enabled: state?.saving != true,
                    itemBuilder: (_) => [
                      PopupMenuItem<void>(
                        height: 48,
                        onTap: () => controller?.setHidden(true),
                        child: const Text('Ẩn hướng dẫn'),
                      ),
                    ],
                  ),
                IconButton(
                  constraints:
                      const BoxConstraints(minWidth: 48, minHeight: 48),
                  tooltip: 'Đóng hướng dẫn',
                  onPressed: () => Navigator.of(context).pop(),
                  icon: const Icon(Icons.close),
                ),
              ],
            ),
            Divider(height: 1, color: c.border),
            Flexible(
              child: SingleChildScrollView(
                key: ValueKey(_step),
                padding: const EdgeInsets.symmetric(vertical: 12),
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.stretch,
                  children: [
                    if (hasGuide && _step == QuickStartStep.explored) ...[
                      DropdownButtonFormField<QuickStartGesture>(
                        key: const ValueKey('quick-start-gesture'),
                        initialValue: _gesture,
                        isExpanded: true,
                        decoration:
                            const InputDecoration(labelText: 'Thao tác'),
                        items: [
                          for (final choice in QuickStartGesture.values)
                            DropdownMenuItem(
                                value: choice, child: Text(choice.label)),
                        ],
                        onChanged: (choice) {
                          if (choice == null) return;
                          _cancelTrial();
                          setState(() {
                            _gesture = choice;
                            _showReaction = false;
                          });
                        },
                      ),
                      const SizedBox(height: 12),
                    ],
                    if (hasGuide) ...[
                      QuickStartIllustration(
                        key: ValueKey((_step, gesture)),
                        gesture: gesture,
                        play: _play,
                      ),
                      const SizedBox(height: 12),
                    ],
                    Text(
                      gestureStep && !hasGuide
                          ? 'Mở bước này khi robot đã kết nối và gửi thông tin tương tác.'
                          : instruction,
                      style: theme.textTheme.bodyMedium,
                    ),
                    if (hasGuide && _step == QuickStartStep.conversation) ...[
                      const SizedBox(height: 8),
                      _SamplePhrase(
                        phrase: _phrases[_sample],
                        copied: _copied,
                        onCopy: _copy,
                        onNext: () => setState(() {
                          _sample = (_sample + 1) % _phrases.length;
                          _copied = false;
                          _copyFailed = false;
                        }),
                      ),
                      if (_copyFailed)
                        Semantics(
                          liveRegion: true,
                          child: const Text('Chọn văn bản để sao chép.'),
                        ),
                    ],
                    if (hasGuide) ...[
                      const SizedBox(height: 12),
                      FilledButton(
                        onPressed: _trialActive(trial)
                            ? null
                            : () {
                                setState(() {
                                  _play++;
                                  _showReaction = !canTry;
                                });
                                if (canTry) controller?.startTrial();
                              },
                        child: Text(canTry ? 'Thử ngay' : 'Xem cách làm'),
                      ),
                      if (_showReaction && !canTry) ...[
                        const SizedBox(height: 8),
                        Semantics(
                            liveRegion: true, child: Text(gesture.reaction)),
                      ],
                      if (gesture == QuickStartGesture.voice &&
                          !readOnlyGuide) ...[
                        const SizedBox(height: 8),
                        if (progress != null && !progress.deskbot)
                          Semantics(
                            liveRegion: true,
                            child: Text(
                              'Chế độ xem hướng dẫn · Cập nhật phần mềm Nemo để thử giọng trực tiếp.',
                              style: theme.textTheme.bodySmall
                                  ?.copyWith(color: c.textSecondary),
                            ),
                          )
                        else
                          _TrialFeedback(
                              trial: trial, online: state?.online == true),
                      ],
                    ],
                  ],
                ),
              ),
            ),
            Divider(height: 1, color: c.border),
            Row(
              children: [
                IconButton(
                  constraints:
                      const BoxConstraints(minWidth: 48, minHeight: 48),
                  tooltip: 'Bước trước',
                  onPressed: position > 0 ? () => _stepTo(position - 1) : null,
                  icon: const Icon(Icons.chevron_left),
                ),
                Expanded(
                  child: Text(
                    'Bước ${position + 1}/${_steps.length}${complete ? ' · Đã xong' : ''}',
                    textAlign: TextAlign.center,
                    style: theme.textTheme.labelLarge,
                  ),
                ),
                IconButton(
                  constraints:
                      const BoxConstraints(minWidth: 48, minHeight: 48),
                  tooltip: 'Bước sau',
                  onPressed: position + 1 < _steps.length
                      ? () => _stepTo(position + 1)
                      : null,
                  icon: const Icon(Icons.chevron_right),
                ),
              ],
            ),
          ],
        ),
      ),
    );
  }
}

class _SamplePhrase extends StatelessWidget {
  const _SamplePhrase({
    required this.phrase,
    required this.copied,
    required this.onCopy,
    required this.onNext,
  });

  final String phrase;
  final bool copied;
  final VoidCallback onCopy;
  final VoidCallback onNext;

  @override
  Widget build(BuildContext context) {
    final c = context.nemoColors;
    return DecoratedBox(
      decoration: BoxDecoration(
        color: c.subtleSurface,
        borderRadius: BorderRadius.circular(12),
        border: Border.all(color: c.border),
      ),
      child: Padding(
        padding: const EdgeInsets.only(left: 12),
        child: Row(
          children: [
            Expanded(
              child: SelectableText(
                phrase,
                style: Theme.of(context).textTheme.bodyMedium,
              ),
            ),
            IconButton(
              constraints: const BoxConstraints(minWidth: 48, minHeight: 48),
              tooltip: 'Câu mẫu khác',
              onPressed: onNext,
              icon: const Icon(Icons.shuffle, size: 20),
            ),
            Semantics(
              liveRegion: copied,
              child: IconButton(
                constraints: const BoxConstraints(minWidth: 48, minHeight: 48),
                tooltip: copied ? 'Đã sao chép' : 'Sao chép câu mẫu',
                onPressed: onCopy,
                icon: Icon(copied ? Icons.check : Icons.content_copy, size: 20),
              ),
            ),
          ],
        ),
      ),
    );
  }
}

class _TrialFeedback extends StatelessWidget {
  const _TrialFeedback({required this.trial, required this.online});

  final TrialStatus trial;
  final bool online;

  @override
  Widget build(BuildContext context) {
    final c = context.nemoColors;
    final message = !online
        ? 'Nemo đang ngoại tuyến.'
        : switch (trial) {
            TrialStatus.idle => null,
            TrialStatus.starting => 'Đang mở lượt thử…',
            TrialStatus.listening => 'Nói với Nemo trong 20 giây.',
            TrialStatus.confirmed => 'Nemo đã nghe thấy bạn.',
            TrialStatus.timedOut => 'Chưa nhận được giọng nói. Hãy thử lại.',
            TrialStatus.offline => 'Đã kết nối lại. Bạn có thể thử lượt mới.',
            TrialStatus.unavailable => 'Chưa mở được lượt thử. Hãy thử lại.',
          };
    if (message == null) return const SizedBox.shrink();
    return Semantics(
      liveRegion: true,
      child: Row(
        children: [
          if (online && trial == TrialStatus.confirmed) ...[
            Icon(Icons.check_circle, size: 18, color: c.successInk),
            const SizedBox(width: 8),
          ],
          Expanded(child: Text(message)),
        ],
      ),
    );
  }
}
