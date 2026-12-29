import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';

import '../theme/nemo_theme.dart';

/// Metadata for an offline bundled real Deskbot photograph.
class DeskbotPhoto {
  const DeskbotPhoto({
    required this.assetPath,
    required this.title,
    required this.caption,
  });

  final String assetPath;
  final String title;
  final String caption;
}

/// Offline-bundled WebP Deskbot showcase images shared across Login, Pairing & Dashboard.
class DeskbotMedia {
  const DeskbotMedia._();

  static const String heroPhotoSmall = 'assets/images/nemo/hero-small.webp';
  static const String heroPhoto = 'assets/images/nemo/hero.webp';
  static const String heroPhotoNight = 'assets/images/nemo/night.webp';
  /// Genuine 8.0 s muted looping WebP clip cut from `chotdiy_web@134221e:demo-one.mp4`.
  static const String heroLoop = 'assets/images/nemo/hero-loop.webp';
  static const String frontPhoto = 'assets/images/nemo/front.webp';
  static const String profilePhoto = 'assets/images/nemo/profile.webp';

  /// Blender 5.3.1 studio renders generated from actual Deskbot-2 CAD STLs.
  static const String cardTouchRender = 'assets/images/nemo/renders/card_touch.webp';
  static const String cardWakeRender =
      'assets/images/nemo/renders/card_wake_conversation.webp';
  static const String cardRestRender = 'assets/images/nemo/renders/card_rest.webp';
  static const String cardTapRender = 'assets/images/nemo/renders/card_tap.webp';
  static const String cardDoubleTapRender =
      'assets/images/nemo/renders/card_double_tap.webp';
  static const String cardSwipeRender = 'assets/images/nemo/renders/card_swipe.webp';

  static const String closeupPhoto = 'assets/images/deskbot/img_8026.webp';
  static const String companionPhoto = 'assets/images/deskbot/img_8034.webp';
  static const String musicPhoto = 'assets/images/deskbot/img_8027.webp';

  /// Selects the authentic local hero asset for the current viewport and theme.
  static String heroFor({required double width, required bool dark}) {
    if (dark) return heroPhotoNight;
    return width < 600 ? heroPhotoSmall : heroPhoto;
  }

  static const List<DeskbotPhoto> gallery = [
    DeskbotPhoto(
        assetPath: heroPhoto,
        title: 'Nemo',
        caption: 'Nemo với đế đỏ và đôi mắt xanh.'),
    DeskbotPhoto(
        assetPath: closeupPhoto,
        title: 'Cận cảnh',
        caption: 'Màn hình tròn và vỏ trắng.'),
    DeskbotPhoto(
        assetPath: companionPhoto,
        title: 'Góc làm việc',
        caption: 'Nemo trên bàn cạnh màn hình máy tính.'),
    DeskbotPhoto(
        assetPath: musicPhoto,
        title: 'Biểu cảm',
        caption: 'Nemo nhìn nghiêng với biểu cảm vui vẻ.'),
    DeskbotPhoto(
        assetPath: 'assets/images/deskbot/img_8030.webp',
        title: 'Đồng hành',
        caption: 'Nemo nhìn từ góc bàn làm việc.'),
    DeskbotPhoto(
        assetPath: 'assets/images/deskbot/img_8035.webp',
        title: 'Nemo trên bàn',
        caption: 'Toàn cảnh góc làm việc.'),
    DeskbotPhoto(
        assetPath: 'assets/images/deskbot/img_8032.webp',
        title: 'Góc nghiêng',
        caption: 'Cận cảnh thân vỏ và đôi mắt xanh.'),
    DeskbotPhoto(
        assetPath: 'assets/images/deskbot/img_8025.webp',
        title: 'Nemo cổ điển',
        caption: 'Nemo với đế đỏ nhìn chính diện.'),
  ];
}

/// Obsidian Studio hero card with a subtle Deskbot photo backdrop and high-contrast gradient scrim.
class DeskbotHeroBackdropCard extends StatelessWidget {
  const DeskbotHeroBackdropCard({
    super.key,
    required this.imagePath,
    required this.child,
    this.padding = const EdgeInsets.all(20),
    this.imageAlignment = const Alignment(0.35, -0.15),
    this.borderRadius = 24,
  });

  final String imagePath;
  final Widget child;
  final EdgeInsetsGeometry padding;
  final AlignmentGeometry imageAlignment;
  final double borderRadius;

  @override
  Widget build(BuildContext context) {
    return Container(
      decoration: BoxDecoration(
        color: NemoTheme.obsidian,
        borderRadius: BorderRadius.circular(borderRadius),
      ),
      child: ClipRRect(
        borderRadius: BorderRadius.circular(borderRadius),
        child: Stack(
          children: [
            Positioned.fill(
              child: Image.asset(
                imagePath,
                fit: BoxFit.cover,
                alignment: imageAlignment,
              ),
            ),
            Positioned.fill(
              child: DecoratedBox(
                decoration: BoxDecoration(
                  gradient: LinearGradient(
                    begin: Alignment.centerLeft,
                    end: Alignment.centerRight,
                    colors: [
                      const Color(0xF20B0B0E),
                      const Color(0xD90B0B0E),
                      const Color(0x880B0B0E),
                    ],
                    stops: const [0.0, 0.56, 1.0],
                  ),
                ),
              ),
            ),
            Positioned.fill(
              child: DecoratedBox(
                decoration: BoxDecoration(
                  gradient: LinearGradient(
                    begin: Alignment.topCenter,
                    end: Alignment.bottomCenter,
                    colors: [
                      const Color(0x660B0B0E),
                      Colors.transparent,
                      const Color(0x990B0B0E),
                    ],
                  ),
                ),
              ),
            ),
            Padding(
              padding: padding,
              child: child,
            ),
          ],
        ),
      ),
    );
  }
}

/// Horizontal scrollable gallery strip of real Deskbot photos with tap-to-zoom preview dialog.
class DeskbotPhotoGalleryStrip extends StatelessWidget {
  const DeskbotPhotoGalleryStrip({
    super.key,
    this.photos = DeskbotMedia.gallery,
    this.eyebrow = 'KHOẢNH KHẮC DESKBOT',
  });

  final List<DeskbotPhoto> photos;
  final String eyebrow;

  void _openPreview(BuildContext context, DeskbotPhoto photo) {
    showDialog<void>(
      context: context,
      barrierColor: const Color(0xCC0B0B0E),
      builder: (dialogContext) {
        return Dialog(
          backgroundColor: NemoTheme.obsidian,
          insetPadding: const EdgeInsets.all(16),
          shape:
              RoundedRectangleBorder(borderRadius: BorderRadius.circular(24)),
          child: ClipRRect(
            borderRadius: BorderRadius.circular(24),
            child: Column(
              mainAxisSize: MainAxisSize.min,
              crossAxisAlignment: CrossAxisAlignment.stretch,
              children: [
                Stack(
                  children: [
                    AspectRatio(
                      aspectRatio: 3 / 4,
                      child: InteractiveViewer(
                        minScale: 1.0,
                        maxScale: 3.5,
                        child: Image.asset(
                          photo.assetPath,
                          fit: BoxFit.cover,
                        ),
                      ),
                    ),
                    Positioned(
                      top: 12,
                      right: 12,
                      child: Material(
                        color: const Color(0xB30B0B0E),
                        shape: const CircleBorder(),
                        child: IconButton(
                          tooltip: 'Đóng',
                          onPressed: () => Navigator.of(dialogContext).pop(),
                          icon: const Icon(
                            CupertinoIcons.xmark,
                            color: Colors.white,
                            size: 18,
                          ),
                        ),
                      ),
                    ),
                  ],
                ),
                Padding(
                  padding: const EdgeInsets.fromLTRB(18, 14, 18, 18),
                  child: Column(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    children: [
                      Text(
                        photo.title,
                        style: const TextStyle(
                          color: Colors.white,
                          fontSize: 16,
                          fontWeight: FontWeight.w700,
                        ),
                      ),
                      const SizedBox(height: 4),
                      Text(
                        photo.caption,
                        style: const TextStyle(
                          color: Color(0xFFD4D4D8),
                          fontSize: 12.5,
                          height: 1.4,
                        ),
                      ),
                    ],
                  ),
                ),
              ],
            ),
          ),
        );
      },
    );
  }

  @override
  Widget build(BuildContext context) {
    return Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      children: [
        Padding(
          padding: const EdgeInsets.symmetric(horizontal: 2),
          child: Row(
            children: [
              Text(eyebrow, style: NemoTheme.eyebrowStyle()),
              const Spacer(),
              Text(
                '${photos.length} ảnh',
                style: const TextStyle(
                  fontSize: 11.5,
                  color: NemoTheme.inkMuted,
                  fontWeight: FontWeight.w600,
                ),
              ),
            ],
          ),
        ),
        const SizedBox(height: 10),
        SizedBox(
          height: 156,
          child: ListView.separated(
            scrollDirection: Axis.horizontal,
            itemCount: photos.length,
            separatorBuilder: (_, __) => const SizedBox(width: 10),
            itemBuilder: (context, index) {
              final photo = photos[index];
              return GestureDetector(
                onTap: () => _openPreview(context, photo),
                child: Container(
                  width: 112,
                  decoration: BoxDecoration(
                    color: NemoTheme.obsidian,
                    borderRadius: BorderRadius.circular(18),
                    border: Border.all(color: NemoTheme.border),
                  ),
                  child: ClipRRect(
                    borderRadius: BorderRadius.circular(17),
                    child: Stack(
                      fit: StackFit.expand,
                      children: [
                        Image.asset(
                          photo.assetPath,
                          fit: BoxFit.cover,
                        ),
                        DecoratedBox(
                          decoration: BoxDecoration(
                            gradient: LinearGradient(
                              begin: Alignment.topCenter,
                              end: Alignment.bottomCenter,
                              colors: [
                                Colors.transparent,
                                const Color(0xD90B0B0E),
                              ],
                              stops: const [0.48, 1.0],
                            ),
                          ),
                        ),
                        Positioned(
                          left: 10,
                          right: 10,
                          bottom: 10,
                          child: Text(
                            photo.title,
                            maxLines: 2,
                            overflow: TextOverflow.ellipsis,
                            style: const TextStyle(
                              color: Colors.white,
                              fontSize: 11.5,
                              fontWeight: FontWeight.w700,
                              height: 1.2,
                            ),
                          ),
                        ),
                      ],
                    ),
                  ),
                ),
              );
            },
          ),
        ),
      ],
    );
  }
}
