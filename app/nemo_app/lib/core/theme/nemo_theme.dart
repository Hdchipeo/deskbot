import 'package:flutter/material.dart';

/// Semantic color extension implementing `docs/design/NEMO_UI_UX_STANDARD.md` v1.0.
@immutable
class NemoColors extends ThemeExtension<NemoColors> {
  const NemoColors({
    required this.canvas,
    required this.surface,
    required this.subtleSurface,
    required this.textPrimary,
    required this.textSecondary,
    required this.textMuted,
    required this.accent,
    required this.accentPressed,
    required this.accentWash,
    required this.accentText,
    required this.onAccent,
    required this.border,
    required this.success,
    required this.successInk,
    required this.successWash,
    required this.warningBg,
    required this.warningBorder,
    required this.warningInk,
    required this.danger,
    required this.dangerSoft,
    required this.disabledBg,
    required this.disabledInk,
    required this.disabledBorder,
  });

  final Color canvas;
  final Color surface;
  final Color subtleSurface;
  final Color textPrimary;
  final Color textSecondary;
  final Color textMuted;
  final Color accent;
  final Color accentPressed;
  final Color accentWash;
  final Color accentText;
  final Color onAccent;
  final Color border;
  final Color success;
  final Color successInk;
  final Color successWash;
  final Color warningBg;
  final Color warningBorder;
  final Color warningInk;
  final Color danger;
  final Color dangerSoft;
  final Color disabledBg;
  final Color disabledInk;
  final Color disabledBorder;

  static const NemoColors light = NemoColors(
    canvas: Color(0xFFF5F5F7),
    surface: Color(0xFFFFFFFF),
    subtleSurface: Color(0xFFF5F5F7),
    textPrimary: Color(0xFF111115),
    textSecondary: Color(0xFF6E6E73),
    textMuted: Color(0xFF8E8E93),
    accent: Color(0xFFFF5C00),
    accentPressed: Color(0xFFE65300),
    accentWash: Color(0xFFFFF0E7),
    accentText: Color(0xFFB34100),
    onAccent: Color(0xFF17120F),
    border: Color(0xFFE5E5EA),
    success: Color(0xFF22C55E),
    successInk: Color(0xFF11703E),
    successWash: Color(0xFFE7F6EE),
    warningBg: Color(0xFFFFF9EA),
    warningBorder: Color(0xFFE6C285),
    warningInk: Color(0xFF754714),
    danger: Color(0xFFC1272D),
    dangerSoft: Color(0xFFFFF0EF),
    disabledBg: Color(0xFFE5E7EB),
    disabledInk: Color(0xFF4B5563),
    disabledBorder: Color(0xFFD1D5DB),
  );

  static const NemoColors dark = NemoColors(
    canvas: Color(0xFF0B0B0E),
    surface: Color(0xFF18181D),
    subtleSurface: Color(0xFF121216),
    textPrimary: Color(0xFFFFFFFF),
    textSecondary: Color(0xFFA1A1AA),
    textMuted: Color(0xFF71717A),
    accent: Color(0xFFFF5C00),
    accentPressed: Color(0xFFE65300),
    accentWash: Color(0xFF302016),
    accentText: Color(0xFFFF8547),
    onAccent: Color(0xFF17120F),
    border: Color(0x1FFFFFFF),
    success: Color(0xFF22C55E),
    successInk: Color(0xFF4ADE80),
    successWash: Color(0x2622C55E),
    warningBg: Color(0xFF2B2214),
    warningBorder: Color(0xFF6B4E1E),
    warningInk: Color(0xFFFCD34D),
    danger: Color(0xFFF87171),
    dangerSoft: Color(0xFF331B1C),
    disabledBg: Color(0xFF272B33),
    disabledInk: Color(0xFFD1D5DB),
    disabledBorder: Color(0xFF4B5563),
  );

  @override
  NemoColors copyWith({
    Color? canvas,
    Color? surface,
    Color? subtleSurface,
    Color? textPrimary,
    Color? textSecondary,
    Color? textMuted,
    Color? accent,
    Color? accentPressed,
    Color? accentWash,
    Color? accentText,
    Color? onAccent,
    Color? border,
    Color? success,
    Color? successInk,
    Color? successWash,
    Color? warningBg,
    Color? warningBorder,
    Color? warningInk,
    Color? danger,
    Color? dangerSoft,
    Color? disabledBg,
    Color? disabledInk,
    Color? disabledBorder,
  }) =>
      NemoColors(
        canvas: canvas ?? this.canvas,
        surface: surface ?? this.surface,
        subtleSurface: subtleSurface ?? this.subtleSurface,
        textPrimary: textPrimary ?? this.textPrimary,
        textSecondary: textSecondary ?? this.textSecondary,
        textMuted: textMuted ?? this.textMuted,
        accent: accent ?? this.accent,
        accentPressed: accentPressed ?? this.accentPressed,
        accentWash: accentWash ?? this.accentWash,
        accentText: accentText ?? this.accentText,
        onAccent: onAccent ?? this.onAccent,
        border: border ?? this.border,
        success: success ?? this.success,
        successInk: successInk ?? this.successInk,
        successWash: successWash ?? this.successWash,
        warningBg: warningBg ?? this.warningBg,
        warningBorder: warningBorder ?? this.warningBorder,
        warningInk: warningInk ?? this.warningInk,
        danger: danger ?? this.danger,
        dangerSoft: dangerSoft ?? this.dangerSoft,
        disabledBg: disabledBg ?? this.disabledBg,
        disabledInk: disabledInk ?? this.disabledInk,
        disabledBorder: disabledBorder ?? this.disabledBorder,
      );

  @override
  NemoColors lerp(ThemeExtension<NemoColors>? other, double t) {
    if (other is! NemoColors) return this;
    return NemoColors(
      canvas: Color.lerp(canvas, other.canvas, t)!,
      surface: Color.lerp(surface, other.surface, t)!,
      subtleSurface: Color.lerp(subtleSurface, other.subtleSurface, t)!,
      textPrimary: Color.lerp(textPrimary, other.textPrimary, t)!,
      textSecondary: Color.lerp(textSecondary, other.textSecondary, t)!,
      textMuted: Color.lerp(textMuted, other.textMuted, t)!,
      accent: Color.lerp(accent, other.accent, t)!,
      accentPressed: Color.lerp(accentPressed, other.accentPressed, t)!,
      accentWash: Color.lerp(accentWash, other.accentWash, t)!,
      accentText: Color.lerp(accentText, other.accentText, t)!,
      onAccent: Color.lerp(onAccent, other.onAccent, t)!,
      border: Color.lerp(border, other.border, t)!,
      success: Color.lerp(success, other.success, t)!,
      successInk: Color.lerp(successInk, other.successInk, t)!,
      successWash: Color.lerp(successWash, other.successWash, t)!,
      warningBg: Color.lerp(warningBg, other.warningBg, t)!,
      warningBorder: Color.lerp(warningBorder, other.warningBorder, t)!,
      warningInk: Color.lerp(warningInk, other.warningInk, t)!,
      danger: Color.lerp(danger, other.danger, t)!,
      dangerSoft: Color.lerp(dangerSoft, other.dangerSoft, t)!,
      disabledBg: Color.lerp(disabledBg, other.disabledBg, t)!,
      disabledInk: Color.lerp(disabledInk, other.disabledInk, t)!,
      disabledBorder: Color.lerp(disabledBorder, other.disabledBorder, t)!,
    );
  }
}

extension NemoThemeContext on BuildContext {
  NemoColors get nemoColors =>
      Theme.of(this).extension<NemoColors>() ??
      (Theme.of(this).brightness == Brightness.dark
          ? NemoColors.dark
          : NemoColors.light);
}

/// Design tokens synchronized with `docs/design/NEMO_UI_UX_STANDARD.md` v1.0.
class NemoTheme {
  const NemoTheme._();

  static const String fontFamily = 'Inter';
  static const List<String> fontFamilyFallback = [
    '.AppleSystemUIFont',
    'Roboto',
    'sans-serif',
  ];

  // Radii & rhythm tokens (standard v1.0 §2.2)
  static const double radiusLarge = 24;
  static const double radiusCard = 16;
  static const double radiusControl = 12;
  static const double minTouchTarget = 48;
  static const double minRowHeight = 56;
  static const double maxContentWidth = 1120;

  // Light consumer-hardware surface tokens
  static const Color canvas = Color(0xFFFFFFFF);
  static const Color surfaceSoft = Color(0xFFF5F5F7);
  static const Color border = Color(0xFFE5E5EA);
  static const Color ink = Color(0xFF111115);
  static const Color inkMuted = Color(0xFF6E6E73);

  // Obsidian hardware card tokens
  static const Color obsidian = Color(0xFF0B0B0E);
  static const Color obsidianSurface = Color(0xFF18181D);
  static const Color obsidianBorder = Color(0xFF272A34);

  // Signature orange accent & contrast ink (standard v1.0 §2.1)
  static const Color accent = Color(0xFFFF5C00);
  static const Color accentPressed = Color(0xFFE65300);
  static const Color accentHover = Color(0xFFFF7530);
  static const Color accentInk = Color(0xFF17120F);
  static const Color accentDeep = Color(0xFFB34100);
  static const Color accentSoft = Color(0xFFFFF0E7);
  static const Color accentWash = accentSoft;

  // Semantic status tokens (WCAG-checked)
  static const Color success = Color(0xFF22C55E);
  static const Color good = Color(0xFF11703E);
  static const Color goodSoft = Color(0xFFE7F6EE);
  static const Color warnBg = Color(0xFFFFF9EA);
  static const Color warnBorder = Color(0xFFE6C285);
  static const Color warnInk = Color(0xFF754714);
  static const Color danger = Color(0xFFC1272D);
  static const Color dangerSoft = Color(0xFFFFF0EF);

  // Explicit high-contrast disabled tokens (P0/P1 fix from UI/UX Review)
  static const Color disabledLightBg = Color(0xFFE5E7EB);
  static const Color disabledLightInk = Color(0xFF4B5563);
  static const Color disabledDarkBg = Color(0xFF272B33);
  static const Color disabledDarkInk = Color(0xFFD1D5DB);
  static const Color disabledDarkBorder = Color(0xFF4B5563);

  static const customizeAccordion = ExpansionTileThemeData(
    tilePadding: EdgeInsets.zero,
    shape: Border(),
    collapsedShape: Border(),
    backgroundColor: Colors.transparent,
    collapsedBackgroundColor: Colors.transparent,
  );

  // Compatibility aliases
  static const Color background = canvas;
  static const Color surface = surfaceSoft;
  static const Color cyanAccent = accent;
  static const Color mintAccent = good;
  static const Color amberAccent = warnInk;
  static const Color textPrimary = ink;
  static const Color textSecondary = inkMuted;

  /// Canonical 8 Eye Themes matching Deskbot-2 firmware (`deskbot_eyes_types.h`).
  static const List<EyeThemeSpec> eyeThemes = [
    EyeThemeSpec(
      key: 'emo_classic',
      label: 'Classic',
      primary: Color(0xFF35DCFF),
      glow: Color(0xFF00A8E8),
      cornerScale: 1.00,
    ),
    EyeThemeSpec(
      key: 'warm_amber',
      label: 'Amber',
      primary: Color(0xFFFFB347),
      glow: Color(0xFFCC7018),
      cornerScale: 1.00,
    ),
    EyeThemeSpec(
      key: 'kawaii_sakura',
      label: 'Sakura',
      primary: Color(0xFFFF77B7),
      glow: Color(0xFFD9458C),
      cornerScale: 1.12,
    ),
    EyeThemeSpec(
      key: 'cyber_mint',
      label: 'Mint',
      primary: Color(0xFF00FFA3),
      glow: Color(0xFF009960),
      cornerScale: 0.55,
    ),
    EyeThemeSpec(
      key: 'matrix_pixel',
      label: 'Matrix',
      primary: Color(0xFF39FF14),
      glow: Color(0xFF188A08),
      cornerScale: 0.42,
      scanlineFx: true,
    ),
    EyeThemeSpec(
      key: 'golden_sunset',
      label: 'Sunset',
      primary: Color(0xFFFFD166),
      glow: Color(0xFFE07A22),
      cornerScale: 1.00,
    ),
    EyeThemeSpec(
      key: 'ice_crystal',
      label: 'Ice',
      primary: Color(0xFFA8F9FF),
      glow: Color(0xFF4EC5E6),
      cornerScale: 0.85,
    ),
    EyeThemeSpec(
      key: 'night_red',
      label: 'Night',
      primary: Color(0xFFFF4D4D),
      glow: Color(0xFF8A1818),
      cornerScale: 0.90,
    ),
  ];

  static final Map<String, Color> eyeThemeColors = {
    for (final t in eyeThemes) t.key: t.primary,
  };

  static final Map<String, String> eyeThemeLabels = {
    for (final t in eyeThemes) t.key: t.label,
  };

  static EyeThemeSpec eyeThemeByKey(String? name) {
    for (final t in eyeThemes) {
      if (t.key == name) return t;
    }
    return eyeThemes.first;
  }

  static Color colorForEyeTheme(String? name) => eyeThemeByKey(name).primary;

  static TextStyle eyebrowStyle({bool dark = false, Color? color}) => TextStyle(
        fontFamily: 'monospace',
        fontSize: 10.5,
        fontWeight: FontWeight.w700,
        letterSpacing: 1.1,
        color: color ?? (dark ? const Color(0xFFA1A1AA) : inkMuted),
      );

  static TextStyle monoStyle({double size = 12, Color? color, FontWeight weight = FontWeight.w600}) =>
      TextStyle(
        fontFamily: 'monospace',
        fontSize: size,
        fontWeight: weight,
        color: color ?? ink,
      );

  static TextTheme _textTheme(NemoColors c) {
    TextStyle base(double size, FontWeight weight, double height, Color color) =>
        TextStyle(
          fontFamily: fontFamily,
          fontFamilyFallback: fontFamilyFallback,
          fontSize: size,
          fontWeight: weight,
          height: height,
          color: color,
        );
    return TextTheme(
      headlineSmall: base(26, FontWeight.w700, 1.25, c.textPrimary),
      titleLarge: base(22, FontWeight.w700, 1.25, c.textPrimary),
      titleMedium: base(18, FontWeight.w600, 1.25, c.textPrimary),
      titleSmall: base(16, FontWeight.w600, 1.3, c.textPrimary),
      bodyLarge: base(16, FontWeight.w400, 1.45, c.textPrimary),
      bodyMedium: base(14, FontWeight.w400, 1.45, c.textPrimary),
      bodySmall: base(13, FontWeight.w400, 1.4, c.textSecondary),
      labelLarge: base(15, FontWeight.w600, 1.25, c.textPrimary),
      labelMedium: base(13, FontWeight.w500, 1.3, c.textSecondary),
      labelSmall: base(12, FontWeight.w500, 1.3, c.textSecondary),
    );
  }

  static ThemeData _buildTheme(Brightness brightness, NemoColors c) {
    final isDark = brightness == Brightness.dark;
    final colorScheme = ColorScheme(
      brightness: brightness,
      primary: c.accent,
      onPrimary: c.onAccent,
      secondary: isDark ? c.surface : obsidian,
      onSecondary: Colors.white,
      surface: c.surface,
      onSurface: c.textPrimary,
      onSurfaceVariant: c.textSecondary,
      surfaceContainerHighest: c.subtleSurface,
      error: c.danger,
      onError: isDark ? obsidian : Colors.white,
      outline: c.border,
    );

    return ThemeData(
      useMaterial3: true,
      brightness: brightness,
      fontFamily: fontFamily,
      fontFamilyFallback: fontFamilyFallback,
      colorScheme: colorScheme,
      extensions: [c],
      textTheme: _textTheme(c),
      scaffoldBackgroundColor: c.canvas,
      dividerColor: c.border,
      appBarTheme: AppBarTheme(
        backgroundColor: c.surface,
        foregroundColor: c.textPrimary,
        surfaceTintColor: Colors.transparent,
        elevation: 0,
        scrolledUnderElevation: 0,
        shape: Border(bottom: BorderSide(color: c.border)),
        titleTextStyle: TextStyle(
          fontFamily: fontFamily,
          fontFamilyFallback: fontFamilyFallback,
          fontSize: 22,
          fontWeight: FontWeight.w700,
          height: 1.25,
          color: c.textPrimary,
        ),
      ),
      cardTheme: CardThemeData(
        color: c.surface,
        surfaceTintColor: Colors.transparent,
        elevation: 0,
        margin: EdgeInsets.zero,
        shape: RoundedRectangleBorder(
          borderRadius: BorderRadius.circular(radiusCard),
          side: BorderSide(color: c.border),
        ),
      ),
      dialogTheme: DialogThemeData(
        backgroundColor: c.surface,
        surfaceTintColor: Colors.transparent,
        shape: RoundedRectangleBorder(
          borderRadius: BorderRadius.circular(radiusLarge),
          side: BorderSide(color: c.border),
        ),
      ),
      bottomSheetTheme: BottomSheetThemeData(
        backgroundColor: c.surface,
        surfaceTintColor: Colors.transparent,
        dragHandleColor: c.textMuted,
        shape: const RoundedRectangleBorder(
          borderRadius: BorderRadius.vertical(top: Radius.circular(radiusLarge)),
        ),
      ),
      popupMenuTheme: PopupMenuThemeData(
        color: c.surface,
        surfaceTintColor: Colors.transparent,
        shape: RoundedRectangleBorder(
          borderRadius: BorderRadius.circular(radiusCard),
          side: BorderSide(color: c.border),
        ),
      ),
      filledButtonTheme: FilledButtonThemeData(
        style: ButtonStyle(
          minimumSize: const WidgetStatePropertyAll(Size(minTouchTarget, minTouchTarget)),
          padding: const WidgetStatePropertyAll(EdgeInsets.symmetric(horizontal: 18, vertical: 12)),
          shape: WidgetStatePropertyAll(
            RoundedRectangleBorder(borderRadius: BorderRadius.circular(radiusControl)),
          ),
          textStyle: const WidgetStatePropertyAll(
            TextStyle(
              fontFamily: fontFamily,
              fontFamilyFallback: fontFamilyFallback,
              fontWeight: FontWeight.w600,
              fontSize: 15,
              height: 1.25,
            ),
          ),
          backgroundColor: WidgetStateProperty.resolveWith((states) {
            if (states.contains(WidgetState.disabled)) return c.disabledBg;
            if (states.contains(WidgetState.pressed)) return c.accentPressed;
            return c.accent;
          }),
          foregroundColor: WidgetStateProperty.resolveWith((states) {
            if (states.contains(WidgetState.disabled)) return c.disabledInk;
            return c.onAccent;
          }),
        ),
      ),
      outlinedButtonTheme: OutlinedButtonThemeData(
        style: ButtonStyle(
          minimumSize: const WidgetStatePropertyAll(Size(minTouchTarget, minTouchTarget)),
          shape: WidgetStatePropertyAll(
            RoundedRectangleBorder(borderRadius: BorderRadius.circular(radiusControl)),
          ),
          side: WidgetStateProperty.resolveWith((states) {
            if (states.contains(WidgetState.disabled)) {
              return BorderSide(color: c.disabledBorder);
            }
            return BorderSide(color: c.border);
          }),
          foregroundColor: WidgetStateProperty.resolveWith((states) {
            if (states.contains(WidgetState.disabled)) return c.disabledInk;
            return c.textPrimary;
          }),
        ),
      ),
      textButtonTheme: TextButtonThemeData(
        style: TextButton.styleFrom(
          minimumSize: const Size(minTouchTarget, minTouchTarget),
          foregroundColor: c.accentText,
          shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(radiusControl)),
        ),
      ),
      inputDecorationTheme: InputDecorationTheme(
        filled: true,
        fillColor: c.subtleSurface,
        contentPadding: const EdgeInsets.symmetric(horizontal: 14, vertical: 14),
        border: OutlineInputBorder(
          borderRadius: BorderRadius.circular(radiusControl),
          borderSide: BorderSide(color: c.border),
        ),
        enabledBorder: OutlineInputBorder(
          borderRadius: BorderRadius.circular(radiusControl),
          borderSide: BorderSide(color: c.border),
        ),
        focusedBorder: OutlineInputBorder(
          borderRadius: BorderRadius.circular(radiusControl),
          borderSide: BorderSide(color: c.accent, width: 1.6),
        ),
      ),
      sliderTheme: SliderThemeData(
        activeTrackColor: c.accent,
        thumbColor: c.accent,
        inactiveTrackColor: c.border,
      ),
      switchTheme: SwitchThemeData(
        thumbColor: WidgetStateProperty.resolveWith((states) {
          if (states.contains(WidgetState.selected)) return Colors.white;
          return c.textSecondary;
        }),
        trackColor: WidgetStateProperty.resolveWith((states) {
          if (states.contains(WidgetState.selected)) return c.accent;
          return c.border;
        }),
      ),
      chipTheme: ChipThemeData(
        backgroundColor: c.subtleSurface,
        selectedColor: c.accentWash,
        side: BorderSide(color: c.border),
        labelStyle: TextStyle(color: c.textPrimary, fontSize: 13, fontWeight: FontWeight.w500),
        shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(999)),
      ),
      navigationBarTheme: NavigationBarThemeData(
        backgroundColor: c.surface,
        surfaceTintColor: Colors.transparent,
        indicatorColor: c.accentWash,
        elevation: 0,
        labelTextStyle: WidgetStateProperty.resolveWith((states) {
          final selected = states.contains(WidgetState.selected);
          return TextStyle(
            fontFamily: fontFamily,
            fontFamilyFallback: fontFamilyFallback,
            fontSize: 11,
            fontWeight: selected ? FontWeight.w600 : FontWeight.w500,
            color: selected ? c.accentText : c.textSecondary,
          );
        }),
      ),
    );
  }

  static ThemeData studio() => _buildTheme(Brightness.light, NemoColors.light);

  static ThemeData studioDark() => _buildTheme(Brightness.dark, NemoColors.dark);

  /// Dark theme alias implementing `NEMO_UI_UX_STANDARD.md` v1.0.
  static ThemeData dark() => studioDark();
}

/// Reusable Deskbot Studio brand wordmark (`Deskbot` + high-contrast `STUDIO`).
class StudioWordmark extends StatelessWidget {
  const StudioWordmark({super.key, this.darkBackground = false, this.subtitle = 'STUDIO'});

  final bool darkBackground;
  final String subtitle;

  @override
  Widget build(BuildContext context) {
    return Row(
      mainAxisSize: MainAxisSize.min,
      children: [
        Container(
          width: 30,
          height: 30,
          decoration: BoxDecoration(
            color: darkBackground ? NemoTheme.accent : NemoTheme.obsidian,
            borderRadius: BorderRadius.circular(9),
          ),
          child: Row(
            mainAxisAlignment: MainAxisAlignment.center,
            children: [
              Container(
                width: 4.5,
                height: 9,
                decoration: BoxDecoration(
                  color: darkBackground ? NemoTheme.accentInk : const Color(0xFF35DCFF),
                  borderRadius: BorderRadius.circular(2.5),
                ),
              ),
              const SizedBox(width: 4),
              Container(
                width: 4.5,
                height: 9,
                decoration: BoxDecoration(
                  color: darkBackground ? NemoTheme.accentInk : const Color(0xFF35DCFF),
                  borderRadius: BorderRadius.circular(2.5),
                ),
              ),
            ],
          ),
        ),
        const SizedBox(width: 9),
        Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          mainAxisSize: MainAxisSize.min,
          children: [
            Row(
              mainAxisSize: MainAxisSize.min,
              children: [
                Text(
                  'Deskbot',
                  style: TextStyle(
                    fontWeight: FontWeight.w800,
                    fontSize: 16,
                    letterSpacing: -0.3,
                    color: darkBackground ? Colors.white : NemoTheme.ink,
                  ),
                ),
                const SizedBox(width: 6),
                Container(
                  padding: const EdgeInsets.symmetric(horizontal: 6, vertical: 2),
                  decoration: BoxDecoration(
                    color: darkBackground ? const Color(0x26FFFFFF) : NemoTheme.surfaceSoft,
                    borderRadius: BorderRadius.circular(6),
                    border: Border.all(
                      color: darkBackground ? const Color(0x3DFFFFFF) : NemoTheme.border,
                    ),
                  ),
                  child: Text(
                    subtitle,
                    style: TextStyle(
                      fontFamily: 'monospace',
                      fontSize: 9.5,
                      fontWeight: FontWeight.w700,
                      letterSpacing: 0.9,
                      color: darkBackground ? const Color(0xE6FFFFFF) : NemoTheme.inkMuted,
                    ),
                  ),
                ),
              ],
            ),
          ],
        ),
      ],
    );
  }
}

/// High-contrast button helper for Obsidian (#0B0B0E) cards matching `.clock-card button` in studio.css.
ButtonStyle studioDarkCardButtonStyle({bool primary = false}) {
  return ButtonStyle(
    minimumSize: const WidgetStatePropertyAll(Size(0, 44)),
    shape: WidgetStatePropertyAll(
      RoundedRectangleBorder(borderRadius: BorderRadius.circular(12)),
    ),
    backgroundColor: WidgetStateProperty.resolveWith((states) {
      if (states.contains(WidgetState.disabled)) return NemoTheme.disabledDarkBg;
      return primary ? NemoTheme.accent : const Color(0x18FFFFFF);
    }),
    foregroundColor: WidgetStateProperty.resolveWith((states) {
      if (states.contains(WidgetState.disabled)) return NemoTheme.disabledDarkInk;
      return primary ? NemoTheme.accentInk : const Color(0xFFF3F4F6);
    }),
    side: WidgetStateProperty.resolveWith((states) {
      if (states.contains(WidgetState.disabled)) {
        return const BorderSide(color: NemoTheme.disabledDarkBorder);
      }
      return BorderSide(
        color: primary ? NemoTheme.accent : const Color(0x45FFFFFF),
      );
    }),
  );
}

class EyeThemeSpec {
  const EyeThemeSpec({
    required this.key,
    required this.label,
    required this.primary,
    required this.glow,
    required this.cornerScale,
    this.scanlineFx = false,
  });

  final String key;
  final String label;
  final Color primary;
  final Color glow;
  final double cornerScale;
  final bool scanlineFx;
}
