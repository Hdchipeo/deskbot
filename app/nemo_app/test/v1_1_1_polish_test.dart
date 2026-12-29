import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/media/deskbot_media.dart';
import 'package:nemo_app/core/theme/nemo_theme.dart';
import 'package:nemo_app/features/dashboard/nemo_home_widgets.dart';
import 'package:nemo_app/features/quick_start/quick_start_illustration.dart';

void main() {
  testWidgets('QuickStartIllustration uses CAD 3D render assets for all 5 gestures',
      (tester) async {
    const expected = {
      QuickStartGesture.voice: DeskbotMedia.cardWakeRender,
      QuickStartGesture.tap: DeskbotMedia.cardTapRender,
      QuickStartGesture.doubleTap: DeskbotMedia.cardDoubleTapRender,
      QuickStartGesture.swipe: DeskbotMedia.cardSwipeRender,
      QuickStartGesture.pet: DeskbotMedia.cardTouchRender,
    };

    for (final entry in expected.entries) {
      await tester.pumpWidget(
        MaterialApp(
          theme: NemoTheme.studio(),
          home: Scaffold(
            body: Center(
              child: QuickStartIllustration(gesture: entry.key, play: 1),
            ),
          ),
        ),
      );
      await tester.pump();
      final images = tester.widgetList<Image>(find.byType(Image));
      final paths = images
          .map((w) => w.image)
          .whereType<AssetImage>()
          .map((a) => a.assetName)
          .toSet();
      expect(paths, contains(entry.value), reason: 'Missing CAD render for ${entry.key}');
    }
  });

  testWidgets('NemoHeroCard plays hero-loop.webp normally and static poster on reduced motion',
      (tester) async {
    Widget buildHero({required bool disableAnimations}) => MaterialApp(
          theme: NemoTheme.studio(),
          builder: (context, child) => MediaQuery(
            data: MediaQuery.of(context)
                .copyWith(disableAnimations: disableAnimations),
            child: child!,
          ),
          home: Scaffold(
            body: NemoHomeHeroCard(
              name: 'Nemo',
              statusLabel: 'Trực tuyến',
              online: true,
              connecting: false,
              activityLabel: 'Hội thoại đang nghỉ',
              power: null,
              runningScenario: null,
              telemetry: const {'ext_pwr': true},
              busy: false,
              hasDevice: true,
              imageHeight: 210,
              onPlay: () {},
              onStop: () {},
            ),
          ),
        );

    await tester.pumpWidget(buildHero(disableAnimations: false));
    await tester.pump();
    final animPaths = tester
        .widgetList<Image>(find.byType(Image))
        .map((w) => w.image)
        .whereType<AssetImage>()
        .map((a) => a.assetName)
        .toSet();
    expect(animPaths, contains(DeskbotMedia.heroLoop));

    await tester.pumpWidget(buildHero(disableAnimations: true));
    await tester.pump();
    final stillPaths = tester
        .widgetList<Image>(find.byType(Image))
        .map((w) => w.image)
        .whereType<AssetImage>()
        .map((a) => a.assetName)
        .toSet();
    expect(stillPaths, isNot(contains(DeskbotMedia.heroLoop)));
    expect(
      stillPaths.contains(DeskbotMedia.heroPhotoSmall) ||
          stillPaths.contains(DeskbotMedia.heroPhoto),
      isTrue,
    );
  });
}
