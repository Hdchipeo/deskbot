#include "deskbot_sd_font.h"

#include <cbin_font.h>
#include <esp_heap_caps.h>
#include <esp_rom_crc.h>
#include <sys/stat.h>

#include <cstdio>
#include <cstring>

LV_FONT_DECLARE(BUILTIN_TEXT_FONT);

namespace deskbot_fw {
namespace {
extern const uint8_t index_bytes[] asm("_binary_deskbot_font_idx_start");
struct Index {
    uint32_t file_size, bitmap_start, metadata_size, count;
};
static_assert(sizeof(lv_font_t) == 36 && sizeof(lv_font_fmt_txt_glyph_dsc_t) == 16);
constexpr char kPath[] = "/sdcard/fonts/font_noto_sans_common_30_4.bin";

// Look up basic glyphs entirely in flash. Only missing characters reach the SD reader.
// The cbin descriptor and offsets are generated at build time, never parsed from FAT.
class CommonFont final : public LvglFont {
public:
    explicit CommonFont(DeskbotSdStorage* sd) : sd_(sd), basic_(BUILTIN_TEXT_FONT) {
        std::memcpy(&index_, index_bytes, sizeof(index_));
        auto meta = index_bytes + sizeof(Index);
        checks_ = meta + index_.metadata_size;
        cache_ = static_cast<Entry*>(heap_caps_calloc(16, sizeof(Entry), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (!cache_) return;
        extra_ = cbin_font_create(const_cast<uint8_t*>(meta));
        if (extra_) {
            extra_->static_bitmap = 0;
            extra_->user_data = this;
            extra_->get_glyph_bitmap = Bitmap;
            basic_.fallback = extra_;
        }
    }
    ~CommonFont() override {
        cbin_font_delete(extra_);
        heap_caps_free(cache_);
    }
    const lv_font_t* font() const override { return extra_ ? &basic_ : nullptr; }
    void SetFallback(const lv_font_t* next) override { extra_->fallback = next; }

private:
    struct Entry {
        uint32_t id;
        uint8_t pixels[512];
    };

    // LVGL runs a single software draw unit. Never wait on another SD user under the display lock.
    const uint8_t* Load(uint32_t id, uint32_t offset, size_t len) {
        auto& entry = cache_[id % 16];
        if (entry.id == id) return entry.pixels;
        auto mutex = sd_->GetIoMutex();
        if (!sd_->IsMounted() || !mutex || xSemaphoreTake(mutex, 0) != pdTRUE) return nullptr;
        entry.id = 0;
        FILE* f = std::fopen(kPath, "rb");
        bool ok = f && std::fseek(f, index_.bitmap_start + offset, SEEK_SET) == 0 &&
                  std::fread(entry.pixels, 1, len, f) == len;
        if (f) std::fclose(f);
        xSemaphoreGive(mutex);
        uint32_t crc;
        std::memcpy(&crc, checks_ + id * sizeof(crc), sizeof(crc));
        if (!ok || esp_rom_crc32_le(0, entry.pixels, len) != crc) return nullptr;
        entry.id = id;
        return entry.pixels;
    }

    static const void* Bitmap(lv_font_glyph_dsc_t* dsc, lv_draw_buf_t* out) {
        auto* self = static_cast<CommonFont*>(dsc->resolved_font->user_data);
        const auto id = dsc->gid.index;
        if (!id || id >= self->index_.count) return nullptr;
        auto fmt = *static_cast<const lv_font_fmt_txt_dsc_t*>(dsc->resolved_font->dsc);
        lv_font_fmt_txt_glyph_dsc_t glyphs[2] = {{}, fmt.glyph_dsc[id]};
        auto& g = glyphs[1];
        const size_t len = (size_t(g.box_w) * g.box_h + 1) / 2;
        if (!len || len > sizeof(Entry::pixels)) return nullptr;
        fmt.glyph_bitmap = self->Load(id, g.bitmap_index, len);
        if (!fmt.glyph_bitmap) return nullptr;
        g.bitmap_index = 0;
        fmt.glyph_dsc = glyphs;
        lv_font_t local = *dsc->resolved_font;
        local.dsc = &fmt;
        auto request = *dsc;
        request.resolved_font = &local;
        request.gid.index = 1;
        return lv_font_get_bitmap_fmt_txt(&request, out);
    }

    DeskbotSdStorage* sd_;
    lv_font_t basic_;
    lv_font_t* extra_ = nullptr;
    Entry* cache_ = nullptr;
    Index index_{};
    const uint8_t* checks_ = nullptr;
};
}  // namespace

std::shared_ptr<LvglFont> OpenCommonFont(DeskbotSdStorage* sd) {
    struct stat st{};
    Index index;
    std::memcpy(&index, index_bytes, sizeof(index));
    if (!sd || !sd->IsMounted() || stat(kPath, &st) || !S_ISREG(st.st_mode) ||
        st.st_size != index.file_size) return {};
    return std::make_shared<CommonFont>(sd);
}
}  // namespace deskbot_fw
