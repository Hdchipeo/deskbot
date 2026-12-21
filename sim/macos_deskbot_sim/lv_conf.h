/**
 * @file lv_conf.h
 * Deskbot-2 macOS Simulator LVGL v9.5.0 configuration.
 * Matches Waveshare ESP32-S3-Touch-AMOLED-1.75 CO5300 RGB565 color depth.
 */

#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_DEPTH 16

/* Stdlib wrappers */
#define LV_USE_STDLIB_MALLOC    LV_STDLIB_BUILTIN
#define LV_USE_STDLIB_STRING    LV_STDLIB_BUILTIN
#define LV_USE_STDLIB_SPRINTF   LV_STDLIB_BUILTIN

#define LV_STDINT_INCLUDE       <stdint.h>
#define LV_STDDEF_INCLUDE       <stddef.h>
#define LV_STDBOOL_INCLUDE      <stdbool.h>
#define LV_INTTYPES_INCLUDE     <inttypes.h>
#define LV_LIMITS_INCLUDE       <limits.h>
#define LV_STDARG_INCLUDE       <stdarg.h>

#define LV_MEM_SIZE             (8 * 1024 * 1024U)
#define LV_MEM_POOL_EXPAND_SIZE 0
#define LV_MEM_ADR              0

/* HAL & Timing (60/120 Hz VSync friendly) */
#define LV_DEF_REFR_PERIOD      8
#define LV_DPI_DEF              130
#define LV_USE_OS               LV_OS_NONE

/* Software renderer */
#define LV_DRAW_BUF_STRIDE_ALIGN 1
#define LV_DRAW_BUF_ALIGN        4
#define LV_USE_DRAW_SW           1
#define LV_DRAW_SW_SUPPORT_RGB565 1
#define LV_DRAW_SW_SUPPORT_RGB565A8 1
#define LV_DRAW_SW_SUPPORT_RGB888 1
#define LV_DRAW_SW_SUPPORT_XRGB8888 1
#define LV_DRAW_SW_SUPPORT_ARGB8888 1
#define LV_DRAW_SW_COMPLEX       1
#define LV_DRAW_SW_SHADOW_CACHE_SIZE 0
#define LV_DRAW_SW_CIRCLE_CACHE_SIZE 4
#define LV_USE_DRAW_SW_ASM       LV_DRAW_SW_ASM_NONE

/* Logging */
#define LV_USE_LOG               1
#define LV_LOG_LEVEL             LV_LOG_LEVEL_WARN
#define LV_LOG_PRINTF            1

/* Assertions */
#define LV_USE_ASSERT_NULL       1
#define LV_USE_ASSERT_MALLOC     1
#define LV_USE_ASSERT_STYLE      0
#define LV_USE_ASSERT_MEM_INTEGRITY 0
#define LV_USE_ASSERT_OBJ        0

/* Fonts */
#define LV_FONT_MONTSERRAT_12    1
#define LV_FONT_MONTSERRAT_14    1
#define LV_FONT_MONTSERRAT_16    1
#define LV_FONT_DEFAULT          &lv_font_montserrat_14

/* Core widgets used by DeskbotEyes + Studio Control Panel */
#define LV_USE_ARC               1
#define LV_USE_BAR               1
#define LV_USE_BUTTON            1
#define LV_USE_BUTTONMATRIX      1
#define LV_USE_CHECKBOX          1
#define LV_USE_IMAGE             1
#define LV_USE_GIF               1
#define LV_USE_LODEPNG           1
#define LV_USE_QRCODE            1
#define LV_USE_FS_STDIO          1
#define LV_FS_STDIO_LETTER       'S'
#define LV_FS_STDIO_PATH         ""
#define LV_FS_STDIO_CACHE_SIZE   0
#define LV_USE_LABEL             1
#define LV_USE_LINE              1
#define LV_USE_SLIDER            1
#define LV_USE_SWITCH            1
#define LV_USE_TEXTAREA          1

/* Layouts */
#define LV_USE_FLEX              1
#define LV_USE_GRID              1

/* Theme */
#define LV_USE_THEME_DEFAULT     1
#define LV_THEME_DEFAULT_DARK    1
#define LV_THEME_DEFAULT_GROW    0

/* Disable unused features for fast compile & parity with embedded target */
#define LV_USE_THORVG_INTERNAL   0
#define LV_BUILD_EXAMPLES        0
#define LV_BUILD_DEMOS           0

#endif /* LV_CONF_H */
