#pragma once

#include <lvgl.h>
#include <cstdint>

namespace deskbot {

enum class PixelSpriteId : uint8_t {
    kNone = 0,
    kSanta,
    kCat,
    kDog,
    kButterfly,
    kGhost,
    kCoffee,
    kRamen,
    kMusicNote,
    kMagnifier,
    kLaptop,
    kSun,
    kRainCloud,
    kCake,
    kGamePad,
    kFish,
    kHeart,
    kVinyl,
    kBoombox,
    kGuitar,
    kDiscoBall,
    kDjDeck,
    kCount
};

inline constexpr uint32_t kPixelSpriteSrcSize = 16;
inline constexpr uint32_t kPixelSpriteScaleFactor = 3;
inline constexpr uint32_t kPixelSpriteScaledSize = kPixelSpriteSrcSize * kPixelSpriteScaleFactor; // 48
inline constexpr uint32_t kPixelSpriteRgb565A8Bytes = kPixelSpriteScaledSize * kPixelSpriteScaledSize * 3U; // 6912

// Decodes a 16x16 2-frame pixel art sprite into an LVGL ARGB8888 pixel buffer.
// Zero dynamic memory allocation; writes directly into caller-owned 256-pixel buffer.
void DecodePixelSprite(PixelSpriteId id,
                       uint8_t frame_idx,
                       uint32_t primary_hex,
                       uint32_t accent_hex,
                       lv_color32_t out_pixels[256]);

// Decodes a 16x16 2-frame pixel sprite pre-scaled 3x3 (48x48) into native LV_COLOR_FORMAT_RGB565A8
// layout: first 48*48*2 bytes RGB565 (stride=96), followed by 48*48 bytes A8 alpha mask (stride=48).
// Zero dynamic allocation; enables 1:1 LVGL fast-path blit with zero affine transform overhead.
void DecodePixelSpriteRgb565A8(PixelSpriteId id,
                               uint8_t frame_idx,
                               uint32_t primary_hex,
                               uint32_t accent_hex,
                               uint8_t out_rgb565a8[kPixelSpriteRgb565A8Bytes]);

} // namespace deskbot
