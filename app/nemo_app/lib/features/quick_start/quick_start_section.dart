import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/providers/app_providers.dart';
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

  Future<void> _open(QuickStartProgress? progress) async {
    final scope = widget.scope;
    final reducedMotion = MediaQuery.disableAnimationsOf(context);
    final panel = _GuidePanel(
      scope: scope,
      hasDevices: widget.hasDevices,
      initialStep: _steps.firstWhere(
        (step) => progress?.completed.contains(step) != true,
        orElse: () => QuickStartStep.explored,
      ),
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

  @override
  Widget build(BuildContext context) {
    super.build(context);
    final scope = widget.scope;
    final state = scope == null ? null : ref.watch(quickStartProvider(scope));
    final controller =
        scope == null ? null : ref.read(quickStartProvider(scope).notifier);
    final progress = state?.progress;
    final count = progress?.completed.length;
    final colors = Theme.of(context).colorScheme;
    if (progress?.hidden == true || count == _steps.length) {
      final hidden = progress?.hidden == true;
      return Card(
        child: Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            ListTile(
              minTileHeight: 52,
              leading: Icon(
                  hidden ? Icons.explore_outlined : Icons.check_circle_outline),
              title: const Text('Hướng dẫn nhanh'),
              trailing: hidden
                  ? TextButton(
                      style: TextButton.styleFrom(minimumSize: _compactTarget),
                      onPressed: state?.saving == true
                          ? null
                          : () => controller?.setHidden(false),
                      child: const Text('Mở lại'),
                    )
                  : const Icon(Icons.chevron_right),
              onTap: hidden ? null : () => _open(progress),
            ),
            if (state?.error == true)
              const Padding(
                padding: EdgeInsets.fromLTRB(16, 0, 16, 12),
                child: Text('Chưa đồng bộ được. Hãy thử lại.'),
              ),
          ],
        ),
      );
    }

    final theme = Theme.of(context);
    return Card(
      child: Padding(
        padding: const EdgeInsets.all(12),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: [
            Row(
              children: [
                Expanded(
                  child: Column(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    children: [
                      Text('Khám phá Nemo',
                          style: theme.textTheme.titleMedium
                              ?.copyWith(fontWeight: FontWeight.w700)),
                      const SizedBox(height: 8),
                      Row(
                        children: [
                          _ProgressBadge(
                              count: count ?? (scope == null ? 0 : null)),
                          const SizedBox(width: 8),
                          Expanded(
                            child: LinearProgressIndicator(
                              value: (count ?? 0) / _steps.length,
                              minHeight: 4,
                              borderRadius: BorderRadius.circular(4),
                              backgroundColor: colors.surfaceContainerHighest,
                            ),
                          ),
                        ],
                      ),
                    ],
                  ),
                ),
                const SizedBox(width: 12),
                ConstrainedBox(
                  constraints: const BoxConstraints(maxWidth: 132),
                  child: FilledButton(
                    onPressed: scope != null && progress == null
                        ? (state?.error == true ? controller?.refresh : null)
                        : () => _open(progress),
                    child: Text(
                      progress == null && state?.error == true
                          ? 'Tải lại'
                          : 'Tiếp tục',
                      textAlign: TextAlign.center,
                    ),
                  ),
                ),
              ],
            ),
            if (state?.error == true)
              Padding(
                padding: const EdgeInsets.only(top: 8),
                child: Text('Chưa đồng bộ được.',
                    style: theme.textTheme.bodySmall),
              ),
          ],
        ),
      ),
    );
  }
}

bool _trialActive(TrialStatus trial) =>
    trial == TrialStatus.starting || trial == TrialStatus.listening;

class _ProgressBadge extends StatelessWidget {
  const _ProgressBadge({required this.count});

  final int? count;

  @override
  Widget build(BuildContext context) {
    final count = this.count;
    final colors = Theme.of(context).colorScheme;
    return Semantics(
      label: count == null
          ? 'Chưa có tiến độ'
          : 'Đã xong $count trên ${_steps.length} bước',
      excludeSemantics: true,
      child: DecoratedBox(
        decoration: BoxDecoration(
          color: colors.surfaceContainerHighest,
          borderRadius: BorderRadius.circular(20),
        ),
        child: Padding(
          padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 4),
          child: Text(
            count == null ? '–/${_steps.length}' : '$count/${_steps.length}',
            style: Theme.of(context)
                .textTheme
                .labelLarge
                ?.copyWith(color: colors.onSurface),
            textAlign: TextAlign.center,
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
  });

  final QuickStartScope? scope;
  final bool hasDevices;
  final QuickStartStep initialStep;

  @override
  ConsumerState<_GuidePanel> createState() => _GuidePanelState();
}

class _GuidePanelState extends ConsumerState<_GuidePanel> {
  static const _phrases = ['Chào Nemo!', 'Kể chuyện nhé.', 'Vì sao trời xanh?'];
  late QuickStartStep _step = widget.initialStep;
  QuickStartGesture _gesture = QuickStartGesture.voice;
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
    final scope = widget.scope;
    final provider = scope == null ? null : quickStartProvider(scope);
    final state = provider == null ? null : ref.watch(provider);
    final controller = provider == null ? null : ref.read(provider.notifier);
    final progress = state?.progress;
    final complete = progress?.completed.contains(_step) == true;
    final position = _step.index;
    final gesture =
        _step == QuickStartStep.explored ? _gesture : QuickStartGesture.voice;
    final gestureStep = position >= QuickStartStep.conversation.index;
    final hasGuide = gestureStep && progress?.deskbot == true;
    final canTry =
        hasGuide && gesture == QuickStartGesture.voice && state?.online == true;
    final trial = state?.trial ?? TrialStatus.idle;
    final theme = Theme.of(context);
    if (scope != null && provider != null) {
      ref.listen(provider, (previous, next) {
        if (next.unavailable || next.progress?.hidden == true) {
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
          : 'Mở Ghép nối Deskbot trên Tổng quan và nhập mã trên robot.',
      QuickStartStep.wifi =>
        'Chọn Wi-Fi trên robot. Tiến độ cập nhật khi Nemo kết nối.',
      QuickStartStep.conversation =>
        'Gọi “Nemo”. Khi robot lắng nghe, nói câu mẫu rồi chờ Nemo trả lời.',
      QuickStartStep.voice => 'Ở gần Nemo và nói rõ khi robot đang lắng nghe.',
      QuickStartStep.explored => gesture.instruction,
    };
    return SafeArea(
      top: false,
      child: Padding(
        padding: const EdgeInsets.fromLTRB(16, 0, 16, 8),
        child: Column(
          mainAxisSize: MainAxisSize.min,
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: [
            Row(
              children: [
                Expanded(
                  child: Semantics(
                    header: true,
                    child: Text(_stepTitles[_step]!,
                        style: theme.textTheme.titleLarge
                            ?.copyWith(fontWeight: FontWeight.w700)),
                  ),
                ),
                const SizedBox(width: 8),
                _ProgressBadge(
                    count: progress?.completed.length ??
                        (scope == null ? 0 : null)),
                if (progress != null)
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
            Divider(height: 1, color: theme.dividerColor),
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
                      if (gesture == QuickStartGesture.voice) ...[
                        const SizedBox(height: 8),
                        _TrialFeedback(
                            trial: trial, online: state?.online == true),
                      ],
                    ],
                  ],
                ),
              ),
            ),
            Divider(height: 1, color: theme.dividerColor),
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
    return DecoratedBox(
      decoration: BoxDecoration(
        color: Theme.of(context).colorScheme.surfaceContainerHighest,
        borderRadius: BorderRadius.circular(12),
      ),
      child: Padding(
        padding: const EdgeInsets.only(left: 12),
        child: Row(
          children: [
            Expanded(
                child: SelectableText(phrase,
                    style: Theme.of(context).textTheme.bodyMedium)),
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
            Icon(Icons.check_circle,
                size: 18, color: Theme.of(context).colorScheme.primary),
            const SizedBox(width: 8),
          ],
          Expanded(child: Text(message)),
        ],
      ),
    );
  }
}
