import 'dart:math' as math;

import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/media/deskbot_media.dart';
import '../../core/theme/nemo_theme.dart';
import 'quick_start_controller.dart';

const _stepLabels = {
  QuickStartStep.paired: 'Kết nối robot',
  QuickStartStep.wifi: 'Wi-Fi',
  QuickStartStep.conversation: 'Hội thoại đầu tiên',
  QuickStartStep.voice: 'Nemo nghe giọng bạn',
  QuickStartStep.explored: 'Thử một tương tác',
};

class QuickStartSection extends ConsumerStatefulWidget {
  const QuickStartSection({super.key, this.scope, required this.hasDevices});

  final QuickStartScope? scope;
  final bool hasDevices;

  @override
  ConsumerState<QuickStartSection> createState() => _QuickStartSectionState();
}

class _QuickStartSectionState extends ConsumerState<QuickStartSection>
    with SingleTickerProviderStateMixin, AutomaticKeepAliveClientMixin {
  static const _examples = [
    'Chào Nemo!',
    'Kể mình một chuyện ngắn.',
    'Vì sao bầu trời có màu xanh?',
  ];

  late final _animation = AnimationController(
    vsync: this,
    duration: const Duration(milliseconds: 2600),
  );
  _Interaction _interaction = _Interaction.voice;
  String? _example;
  bool _showHint = false;

  @override
  bool get wantKeepAlive => true;

  void _animate() {
    if (!MediaQuery.disableAnimationsOf(context)) _animation.forward(from: 0);
  }

  @override
  void dispose() {
    _animation.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    super.build(context);
    final scope = widget.scope;
    final value = scope == null ? null : ref.watch(quickStartProvider(scope));
    final controller =
        scope == null ? null : ref.read(quickStartProvider(scope).notifier);
    final progress = value?.progress;
    final completed = progress?.completed ?? const <QuickStartStep>{};
    final busy = value?.trial == TrialStatus.starting ||
        value?.trial == TrialStatus.listening;
    final hidden = progress?.hidden == true;
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        _Panel(
          child: Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              SizedBox(
                width: double.infinity,
                child: Wrap(
                  alignment: WrapAlignment.spaceBetween,
                  crossAxisAlignment: WrapCrossAlignment.center,
                  spacing: 8,
                  children: [
                    Text('Làm quen với Nemo',
                        style: Theme.of(context).textTheme.titleMedium),
                    if (progress != null)
                      TextButton(
                        onPressed: value?.saving == true
                            ? null
                            : () => controller?.setHidden(!hidden),
                        child: Text(hidden ? 'Mở lại hướng dẫn' : 'Ẩn'),
                      ),
                  ],
                ),
              ),
              if (!hidden) ...[
                if (scope != null && progress == null)
                  Padding(
                    padding: const EdgeInsets.only(top: 8),
                    child: Text(value?.error == true
                        ? 'Chưa tải được hướng dẫn.'
                        : 'Đang tải tiến độ…'),
                  )
                else ...[
                  Semantics(
                    label:
                        '${completed.length} trên ${_stepLabels.length} bước',
                    child: ExcludeSemantics(
                      child: LinearProgressIndicator(
                        value: completed.length / _stepLabels.length,
                        minHeight: 4,
                        backgroundColor: NemoTheme.border,
                        borderRadius: BorderRadius.circular(4),
                      ),
                    ),
                  ),
                  const SizedBox(height: 8),
                  Wrap(
                    spacing: 14,
                    runSpacing: 4,
                    children: [
                      for (final step in QuickStartStep.values)
                        _Step(
                          label: _stepLabels[step]!,
                          complete: completed.contains(step),
                        ),
                    ],
                  ),
                  if (scope == null)
                    Padding(
                      padding: const EdgeInsets.only(top: 8),
                      child: Text(widget.hasDevices
                          ? 'Chọn một robot để xem tiến độ.'
                          : 'Ghép nối robot để bắt đầu.'),
                    ),
                ],
              ],
              if (value?.error == true)
                Wrap(
                  crossAxisAlignment: WrapCrossAlignment.center,
                  children: [
                    if (progress != null) const Text('Chưa đồng bộ được.'),
                    TextButton(
                        onPressed: controller?.refresh,
                        child: const Text('Tải lại')),
                  ],
                ),
            ],
          ),
        ),
        if (!hidden && progress?.deskbot == true) ...[
          const SizedBox(height: 8),
          _Panel(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text('Tương tác với Nemo',
                    style: Theme.of(context).textTheme.titleMedium),
                const SizedBox(height: 8),
                Wrap(
                  spacing: 6,
                  runSpacing: 2,
                  children: [
                    for (final item in _Interaction.values)
                      ChoiceChip(
                        label: Text(item.label),
                        selected: _interaction == item,
                        showCheckmark: false,
                        onSelected: (selected) {
                          if (!selected) return;
                          controller?.cancelTrial();
                          setState(() {
                            _interaction = item;
                            _showHint = false;
                          });
                          _animate();
                        },
                      ),
                  ],
                ),
                const SizedBox(height: 8),
                Row(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    _Demo(interaction: _interaction, animation: _animation),
                    const SizedBox(width: 12),
                    Expanded(
                      child: Column(
                        crossAxisAlignment: CrossAxisAlignment.start,
                        children: [
                          Text(_interaction.instruction),
                          const SizedBox(height: 4),
                          OutlinedButton(
                            onPressed: busy
                                ? null
                                : () {
                                    _animate();
                                    if (_interaction == _Interaction.voice &&
                                        value?.online == true) {
                                      controller?.startTrial();
                                    } else {
                                      setState(() => _showHint = true);
                                    }
                                  },
                            child: const Text('Thử ngay'),
                          ),
                        ],
                      ),
                    ),
                  ],
                ),
                if (_interaction == _Interaction.voice)
                  _TrialFeedback(
                    trial: value!.trial,
                    online: value.online,
                  )
                else
                  Padding(
                    padding: const EdgeInsets.only(top: 6),
                    child: Text(
                      _showHint ? _interaction.hint : 'Hướng dẫn trên robot',
                      style: Theme.of(context).textTheme.bodySmall,
                    ),
                  ),
              ],
            ),
          ),
          const SizedBox(height: 8),
          _Panel(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text('Thử nói với Nemo',
                    style: Theme.of(context).textTheme.titleMedium),
                const SizedBox(height: 4),
                if (_example == null) const Text('Chọn một câu để tập nói.'),
                Wrap(
                  spacing: 6,
                  children: [
                    for (final phrase in _examples)
                      ChoiceChip(
                        label: Text(phrase),
                        selected: _example == phrase,
                        showCheckmark: false,
                        onSelected: (selected) =>
                            setState(() => _example = selected ? phrase : null),
                      ),
                  ],
                ),
                if (_example != null)
                  Semantics(
                    liveRegion: true,
                    child: Text(
                        'Gọi “Nemo”, đợi robot lắng nghe rồi nói “$_example”'),
                  ),
              ],
            ),
          ),
        ],
      ],
    );
  }
}

class _Panel extends StatelessWidget {
  const _Panel({required this.child});

  final Widget child;

  @override
  Widget build(BuildContext context) => Card(
        margin: EdgeInsets.zero,
        child: Padding(padding: const EdgeInsets.all(14), child: child),
      );
}

class _Step extends StatelessWidget {
  const _Step({required this.label, required this.complete});

  final String label;
  final bool complete;

  @override
  Widget build(BuildContext context) => Semantics(
        label: label,
        value: complete ? 'Đã xong' : 'Chưa xong',
        excludeSemantics: true,
        child: Row(
          mainAxisSize: MainAxisSize.min,
          children: [
            Icon(complete ? Icons.check_circle : Icons.radio_button_unchecked,
                size: 16,
                color: complete
                    ? NemoTheme.accent
                    : Theme.of(context).colorScheme.outline),
            const SizedBox(width: 5),
            Flexible(
                child:
                    Text(label, style: Theme.of(context).textTheme.bodySmall)),
          ],
        ),
      );
}

enum _Interaction {
  voice('Gọi Nemo', 'Gọi “Nemo”. Khi robot lắng nghe, nói “Chào Nemo!”.',
      Icons.graphic_eq, ''),
  tap('Chạm', 'Chạm nhẹ một lần vào mắt Nemo.', Icons.touch_app_outlined,
      'Khi rảnh, Nemo phản ứng ở phía bạn chạm. Nếu đang ngủ nhẹ, chạm để đánh thức.'),
  doubleTap('Chạm hai lần', 'Chạm nhanh hai lần vào màn hình.', Icons.touch_app,
      'Nemo bật hội thoại hoặc dừng âm thanh, kịch bản đang chạy.'),
  swipe('Vuốt ngang', 'Vuốt sang trái khi Nemo đang rảnh.', Icons.swipe,
      'Nemo liếc trái và có thể chuyển kịch bản hoặc bài nhạc.'),
  pet('Vuốt trán', 'Vuốt chậm phần trên màn hình.', Icons.gesture,
      'Khi rảnh, Nemo có thể phát tiếng rừ rừ.'),
  button(
      'Nút BOOT',
      'Bấm nút BOOT một lần khi Nemo đang rảnh.',
      Icons.radio_button_checked,
      'Nút mở hội thoại, hoặc dừng nhạc và báo thức đang phát.');

  const _Interaction(this.label, this.instruction, this.icon, this.hint);
  final String label;
  final String instruction;
  final IconData icon;
  final String hint;
}

class _Demo extends StatelessWidget {
  const _Demo({required this.interaction, required this.animation});

  final _Interaction interaction;
  final Animation<double> animation;

  @override
  Widget build(BuildContext context) {
    final reducedMotion = MediaQuery.disableAnimationsOf(context);
    return ExcludeSemantics(
      child: ClipRRect(
        borderRadius: BorderRadius.circular(12),
        child: SizedBox.square(
          dimension: 76,
          child: Stack(
            fit: StackFit.expand,
            children: [
              Image.asset(DeskbotMedia.closeupPhoto, fit: BoxFit.cover),
              Positioned(
                bottom: 5,
                right: 5,
                child: AnimatedBuilder(
                  animation: animation,
                  builder: (context, child) {
                    final phase = reducedMotion ? 0.0 : animation.value;
                    final slide = interaction == _Interaction.swipe ||
                        interaction == _Interaction.pet;
                    final envelope = math.sin(phase * math.pi);
                    final pulse = switch (interaction) {
                      _Interaction.voice =>
                        math.sin(phase * 6 * math.pi) * envelope,
                      _Interaction.doubleTap =>
                        math.sin(phase * 2 * math.pi).abs(),
                      _ => envelope,
                    };
                    return Transform.translate(
                      offset: Offset(slide ? -22 * pulse.abs() : 0, 0),
                      child: Transform.scale(
                          scale: slide ? 1 : 1 + 0.15 * pulse, child: child),
                    );
                  },
                  child: DecoratedBox(
                    decoration: const BoxDecoration(
                        color: NemoTheme.obsidian, shape: BoxShape.circle),
                    child: Padding(
                      padding: const EdgeInsets.all(5),
                      child:
                          Icon(interaction.icon, size: 17, color: Colors.white),
                    ),
                  ),
                ),
              ),
            ],
          ),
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
            TrialStatus.starting => 'Đang chuẩn bị lượt thử…',
            TrialStatus.listening => 'Nói câu mẫu trong 20 giây.',
            TrialStatus.confirmed => 'Nemo đã nghe thấy bạn.',
            TrialStatus.timedOut =>
              'Chưa nhận được giọng nói. Bạn có thể thử lại.',
            TrialStatus.offline =>
              'Đã kết nối lại. Bấm Thử ngay để bắt đầu lượt mới.',
            TrialStatus.unavailable =>
              'Chưa bắt đầu được lượt thử. Bạn có thể thử lại.',
          };
    if (message == null) return const SizedBox.shrink();
    return Padding(
      padding: const EdgeInsets.only(top: 6),
      child: Semantics(
        liveRegion: true,
        child: Row(
          children: [
            if (online && trial == TrialStatus.confirmed) ...[
              const Icon(Icons.check_circle, size: 18, color: NemoTheme.accent),
              const SizedBox(width: 6),
            ],
            Expanded(
                child: Text(message,
                    style: Theme.of(context).textTheme.bodySmall)),
          ],
        ),
      ),
    );
  }
}
