import 'package:flutter/material.dart';

/// Design tokens synchronized with Deskbot STUDIO (`studio.css` / deskbot.chotdiy.store).
class NemoTheme {
  const NemoTheme._();

  // Light consumer-hardware surface tokens
  static const Color canvas = Color(0xFFFFFFFF);
  static const Color surfaceSoft = Color(0xFFF5F5F7);
  static const Color border = Color(0xFFE5E5EA);
  static const Color ink = Color(0xFF111115);
  static const Color inkMuted = Color(0xFF6E6E73);

  // Obsidian hardware card tokens
  static const Color obsidian = Color(0xFF0B0B0E);
  static const Color obsidianSurface = Color(0xFF15171C);
  static const Color obsidianBorder = Color(0xFF272A34);

  // Signature orange accent & contrast ink
  static const Color accent = Color(0xFFFF5500);
  static const Color accentHover = Color(0xFFFF7530);
  static const Color accentInk = Color(0xFF17120F);
  static const Color accentDeep = Color(0xFF9A3500);
  static const Color accentSoft = Color(0xFFFFF1E8);

  // Semantic status tokens (WCAG-checked)
  static const Color good = Color(0xFF148449);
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

  static ThemeData studio() {
    const colorScheme = ColorScheme.light(
      primary: accent,
      onPrimary: accentInk,
      secondary: obsidian,
      onSecondary: Colors.white,
      surface: canvas,
      onSurface: ink,
      surfaceContainerHighest: surfaceSoft,
      error: danger,
      onError: Colors.white,
      outline: border,
    );

    return ThemeData(
      useMaterial3: true,
      brightness: Brightness.light,
      colorScheme: colorScheme,
      scaffoldBackgroundColor: canvas,
      dividerColor: border,
      appBarTheme: const AppBarTheme(
        backgroundColor: canvas,
        foregroundColor: ink,
        surfaceTintColor: Colors.transparent,
        elevation: 0,
        scrolledUnderElevation: 0,
        shape: Border(bottom: BorderSide(color: border)),
      ),
      cardTheme: CardThemeData(
        color: canvas,
        surfaceTintColor: Colors.transparent,
        elevation: 0,
        margin: EdgeInsets.zero,
        shape: RoundedRectangleBorder(
          borderRadius: BorderRadius.circular(22),
          side: const BorderSide(color: border),
        ),
      ),
      filledButtonTheme: FilledButtonThemeData(
        style: ButtonStyle(
          minimumSize: const WidgetStatePropertyAll(Size(0, 46)),
          padding: const WidgetStatePropertyAll(EdgeInsets.symmetric(horizontal: 18, vertical: 12)),
          shape: WidgetStatePropertyAll(
            RoundedRectangleBorder(borderRadius: BorderRadius.circular(14)),
          ),
          textStyle: const WidgetStatePropertyAll(
            TextStyle(fontWeight: FontWeight.w700, fontSize: 14),
          ),
          backgroundColor: WidgetStateProperty.resolveWith((states) {
            if (states.contains(WidgetState.disabled)) return disabledLightBg;
            return accent;
          }),
          foregroundColor: WidgetStateProperty.resolveWith((states) {
            if (states.contains(WidgetState.disabled)) return disabledLightInk;
            return accentInk;
          }),
        ),
      ),
      outlinedButtonTheme: OutlinedButtonThemeData(
        style: ButtonStyle(
          minimumSize: const WidgetStatePropertyAll(Size(0, 44)),
          shape: WidgetStatePropertyAll(
            RoundedRectangleBorder(borderRadius: BorderRadius.circular(14)),
          ),
          side: WidgetStateProperty.resolveWith((states) {
            if (states.contains(WidgetState.disabled)) {
              return const BorderSide(color: Color(0xFFD1D5DB));
            }
            return const BorderSide(color: border);
          }),
          foregroundColor: WidgetStateProperty.resolveWith((states) {
            if (states.contains(WidgetState.disabled)) return disabledLightInk;
            return ink;
          }),
        ),
      ),
      inputDecorationTheme: InputDecorationTheme(
        filled: true,
        fillColor: surfaceSoft,
        contentPadding: const EdgeInsets.symmetric(horizontal: 14, vertical: 14),
        border: OutlineInputBorder(
          borderRadius: BorderRadius.circular(14),
          borderSide: const BorderSide(color: border),
        ),
        enabledBorder: OutlineInputBorder(
          borderRadius: BorderRadius.circular(14),
          borderSide: const BorderSide(color: border),
        ),
        focusedBorder: OutlineInputBorder(
          borderRadius: BorderRadius.circular(14),
          borderSide: const BorderSide(color: accent, width: 1.6),
        ),
      ),
      sliderTheme: const SliderThemeData(
        activeTrackColor: accent,
        thumbColor: accent,
        inactiveTrackColor: Color(0xFFE5E5EA),
      ),
      switchTheme: SwitchThemeData(
        thumbColor: WidgetStateProperty.resolveWith((states) {
          if (states.contains(WidgetState.selected)) return Colors.white;
          return inkMuted;
        }),
        trackColor: WidgetStateProperty.resolveWith((states) {
          if (states.contains(WidgetState.selected)) return accent;
          return const Color(0xFFE5E5EA);
        }),
      ),
      chipTheme: ChipThemeData(
        backgroundColor: surfaceSoft,
        selectedColor: accentSoft,
        side: const BorderSide(color: border),
        labelStyle: const TextStyle(color: ink, fontSize: 12, fontWeight: FontWeight.w600),
        shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(999)),
      ),
      navigationBarTheme: NavigationBarThemeData(
        backgroundColor: canvas,
        surfaceTintColor: Colors.transparent,
        indicatorColor: accentSoft,
        elevation: 0,
        labelTextStyle: WidgetStateProperty.resolveWith((states) {
          final selected = states.contains(WidgetState.selected);
          return TextStyle(
            fontSize: 11,
            fontWeight: selected ? FontWeight.w700 : FontWeight.w500,
            color: selected ? accentDeep : inkMuted,
          );
        }),
      ),
    );
  }

  /// Backward-compatible alias.
  static ThemeData dark() => studio();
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
