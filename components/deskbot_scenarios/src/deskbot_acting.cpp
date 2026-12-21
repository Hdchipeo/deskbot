#include "deskbot_acting.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace deskbot {
namespace {
constexpr float pi = 3.14159265358979323846f;
constexpr uint32_t cyan = 0x26D9FF, pale = 0xA9F5FF, dark = 0x073A50;
float clamp(float x, float lo = 0, float hi = 1) {
  return std::max(lo, std::min(hi, x));
}
float ease(float x) {
  x = clamp(x);
  return x * x * x * (10 + x * (-15 + 6 * x));
}
float ramp(float t, float a, float b) { return ease((t - a) / (b - a)); }
float pulse(float t, float a, float b) {
  if (t < a || t > b)
    return 0;
  return std::sin((t - a) / (b - a) * pi);
}
void visible(lv_obj_t *o, bool v) {
  if (o == nullptr)
    return;
  if (v)
    lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
  else
    lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

inline uint16_t Rgb888To565(uint32_t rgb) {
  const uint16_t r = static_cast<uint16_t>((rgb >> 19) & 0x1FU);
  const uint16_t g = static_cast<uint16_t>((rgb >> 10) & 0x3FU);
  const uint16_t b = static_cast<uint16_t>((rgb >> 3) & 0x1FU);
  return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

inline void FillSpan565(uint8_t *base, int32_t stride_bytes, int32_t bx1,
                        int32_t by1, int32_t y, int32_t x1, int32_t x2,
                        int32_t cx1, int32_t cx2, uint16_t col) {
  if (x1 > x2)
    std::swap(x1, x2);
  const int32_t sx1 = std::max(x1, cx1);
  const int32_t sx2 = std::min(x2, cx2);
  if (sx1 > sx2)
    return;
  uint16_t *row =
      reinterpret_cast<uint16_t *>(base + (y - by1) * stride_bytes);
  for (int32_t x = sx1 - bx1; x <= sx2 - bx1; ++x) {
    row[x] = col;
  }
}

void FillRoundedRect565(uint8_t *base, int32_t stride_bytes, int32_t bx1,
                        int32_t by1, int32_t x1, int32_t y1, int32_t x2,
                        int32_t y2, int32_t r, int32_t cx1, int32_t cy1,
                        int32_t cx2, int32_t cy2, uint16_t col) {
  if (x1 > x2 || y1 > y2)
    return;
  const int32_t ry1 = std::max(y1, cy1);
  const int32_t ry2 = std::min(y2, cy2);
  if (ry1 > ry2)
    return;
  const int32_t max_r = std::min((x2 - x1 + 1) / 2, (y2 - y1 + 1) / 2);
  r = std::clamp<int32_t>(r, 0, max_r);
  if (r <= 1) {
    for (int32_t y = ry1; y <= ry2; ++y) {
      FillSpan565(base, stride_bytes, bx1, by1, y, x1, x2, cx1, cx2, col);
    }
    return;
  }
  const int32_t r2 = r * r;
  for (int32_t y = ry1; y <= ry2; ++y) {
    int32_t inset = 0;
    if (y < y1 + r) {
      const int32_t dy = (y1 + r) - y;
      int32_t dx = r;
      while (dx > 0 && (dx * dx + dy * dy) > r2)
        --dx;
      inset = r - dx;
    } else if (y > y2 - r) {
      const int32_t dy = y - (y2 - r);
      int32_t dx = r;
      while (dx > 0 && (dx * dx + dy * dy) > r2)
        --dx;
      inset = r - dx;
    }
    FillSpan565(base, stride_bytes, bx1, by1, y, x1 + inset, x2 - inset, cx1,
                cx2, col);
  }
}

void FillTriangle565(uint8_t *base, int32_t stride_bytes, int32_t bx1,
                     int32_t by1, int32_t x0, int32_t y0, int32_t x1,
                     int32_t y1, int32_t x2, int32_t y2, int32_t cx1,
                     int32_t cy1, int32_t cx2, int32_t cy2, uint16_t col) {
  if (y0 > y1) {
    std::swap(y0, y1);
    std::swap(x0, x1);
  }
  if (y1 > y2) {
    std::swap(y1, y2);
    std::swap(x1, x2);
  }
  if (y0 > y1) {
    std::swap(y0, y1);
    std::swap(x0, x1);
  }
  if (y0 == y2 || y2 < cy1 || y0 > cy2)
    return;
  const int32_t total_h = y2 - y0;
  const int32_t sy1 = std::max(y0, cy1);
  const int32_t sy2 = std::min(y2, cy2);
  for (int32_t y = sy1; y <= sy2; ++y) {
    const bool second_half = (y > y1) || (y1 == y0);
    const int32_t seg_h = second_half ? (y2 - y1) : (y1 - y0);
    const int32_t xa = x0 + ((x2 - x0) * (y - y0)) / total_h;
    int32_t xb = xa;
    if (seg_h > 0) {
      xb = second_half ? (x1 + ((x2 - x1) * (y - y1)) / seg_h)
                       : (x0 + ((x1 - x0) * (y - y0)) / seg_h);
    }
    FillSpan565(base, stride_bytes, bx1, by1, y, xa, xb, cx1, cx2, col);
  }
}

void DrawThickLine565(uint8_t *base, int32_t stride_bytes, int32_t bx1,
                      int32_t by1, int32_t x0, int32_t y0, int32_t x1,
                      int32_t y1, int32_t width, int32_t cx1, int32_t cy1,
                      int32_t cx2, int32_t cy2, uint16_t col) {
  const int32_t r = std::max<int32_t>(0, width / 2);
  const int32_t min_x = std::min(x0, x1) - r - 1;
  const int32_t max_x = std::max(x0, x1) + r + 1;
  const int32_t min_y = std::min(y0, y1) - r - 1;
  const int32_t max_y = std::max(y0, y1) + r + 1;
  if (max_x < cx1 || min_x > cx2 || max_y < cy1 || min_y > cy2)
    return;

  // Axis-aligned segments reduce to direct span fills
  if (y0 == y1) {
    const int32_t sx1 = std::min(x0, x1);
    const int32_t sx2 = std::max(x0, x1);
    const int32_t sy1 = std::max(y0 - r, cy1);
    const int32_t sy2 = std::min(y0 + r, cy2);
    for (int32_t y = sy1; y <= sy2; ++y) {
      FillSpan565(base, stride_bytes, bx1, by1, y, sx1, sx2, cx1, cx2, col);
    }
    return;
  }
  if (x0 == x1) {
    const int32_t sy1 = std::max(std::min(y0, y1), cy1);
    const int32_t sy2 = std::min(std::max(y0, y1), cy2);
    for (int32_t y = sy1; y <= sy2; ++y) {
      FillSpan565(base, stride_bytes, bx1, by1, y, x0 - r, x0 + r, cx1, cx2, col);
    }
    return;
  }

  int32_t dx = std::abs(x1 - x0);
  int32_t dy = -std::abs(y1 - y0);
  const int32_t sx = (x0 < x1) ? 1 : -1;
  const int32_t sy = (y0 < y1) ? 1 : -1;
  int32_t err = dx + dy;

  const int32_t r2 = r * r + (r > 1 ? r / 2 : 0);
  while (true) {
    if (width <= 1) {
      if (x0 >= cx1 && x0 <= cx2 && y0 >= cy1 && y0 <= cy2) {
        uint16_t *row =
            reinterpret_cast<uint16_t *>(base + (y0 - by1) * stride_bytes);
        row[x0 - bx1] = col;
      }
    } else if (width == 2) {
      for (int32_t oy = 0; oy <= 1; ++oy) {
        const int32_t py = y0 + oy;
        if (py < cy1 || py > cy2)
          continue;
        uint16_t *row =
            reinterpret_cast<uint16_t *>(base + (py - by1) * stride_bytes);
        if (x0 >= cx1 && x0 <= cx2)
          row[x0 - bx1] = col;
        if (x0 + 1 >= cx1 && x0 + 1 <= cx2)
          row[(x0 + 1) - bx1] = col;
      }
    } else {
      for (int32_t oy = -r; oy <= r; ++oy) {
        const int32_t py = y0 + oy;
        if (py < cy1 || py > cy2)
          continue;
        int32_t ox = r;
        while (ox > 0 && (ox * ox + oy * oy) > r2)
          --ox;
        FillSpan565(base, stride_bytes, bx1, by1, py, x0 - ox, x0 + ox, cx1,
                    cx2, col);
      }
    }
    if (x0 == x1 && y0 == y1)
      break;
    const int32_t e2 = err * 2;
    if (e2 >= dy) {
      err += dy;
      x0 += sx;
    }
    if (e2 <= dx) {
      err += dx;
      y0 += sy;
    }
  }
}
} // namespace
const char *ActingRig::Name(size_t i) {
  return i < Count() ? RigRecipeAt(i).name : "";
}
const char *ActingRig::Title(size_t i) {
  return i < Count() ? RigRecipeAt(i).title : "";
}
bool ActingRig::Init(lv_obj_t *parent) {
  root_ = lv_obj_create(parent);
  if (!root_)
    return false;
  lv_obj_remove_style_all(root_);
  lv_obj_set_size(root_, 466, 466);
  lv_obj_set_pos(root_, 0, 0);
  lv_obj_set_style_opa(root_, 255, 0);
  const auto flags = static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE |
                                                LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(root_, flags);
  lv_obj_add_event_cb(root_, DrawMainCb, LV_EVENT_DRAW_MAIN, this);

  demo_label_ = lv_label_create(root_);
  if (!demo_label_)
    return false;
  lv_label_set_text_static(demo_label_, "DEMO");
  lv_obj_set_style_text_font(demo_label_, LV_FONT_DEFAULT, 0);
  lv_obj_set_style_text_color(demo_label_, lv_color_hex(0x91C6DD), 0);
  lv_obj_set_pos(demo_label_, 214, 400);
  visible(demo_label_, false);
  visible(root_, false);
  root_visible_ = false;
  return true;
}
bool ActingRig::Start(const char *name, uint32_t duration_ms) {
  recipe_ = FindRigRecipe(name);
  kind_ = recipe_ ? static_cast<int>(recipe_->variant) : -1;
  if (!recipe_)
    return false;
  duration_ms_ = std::max<uint32_t>(500U, duration_ms);
  inputs_ = {};
  last_head_ = last_blink_ = -1;
  last_render_ms_ = 0;
  phase_ = 0;
  overflow_ = false;
  prev_x1_ = prev_y1_ = 466;
  prev_x2_ = prev_y2_ = -1;
  Begin();
  End();
  visible(demo_label_, false);
  visible(root_, true);
  root_visible_ = true;
  lv_obj_move_foreground(root_);
  return true;
}
void ActingRig::Stop(DeskbotEyes *eyes) {
  kind_ = -1;
  recipe_ = nullptr;
  used_strokes_ = used_solids_ = used_polygons_ = 0;
  if (root_ && root_visible_ && prev_x1_ <= prev_x2_ && prev_y1_ <= prev_y2_) {
    lv_area_t dirty{std::max<int16_t>(0, prev_x1_),
                    std::max<int16_t>(0, prev_y1_),
                    std::min<int16_t>(465, prev_x2_),
                    std::min<int16_t>(465, prev_y2_)};
    lv_obj_invalidate_area(root_, &dirty);
  }
  prev_x1_ = prev_y1_ = 466;
  prev_x2_ = prev_y2_ = -1;
  cur_x1_ = cur_y1_ = 466;
  cur_x2_ = cur_y2_ = -1;
  if (root_) {
    visible(root_, false);
    root_visible_ = false;
  }
  if (eyes) {
    eyes->ClearGazeOverride();
    eyes->SetMouthOverride(KawaiiMouthType::kNone, false);
  }
}
void ActingRig::ExpandDirty(int16_t x1, int16_t y1, int16_t x2, int16_t y2) {
  cur_x1_ = std::min(cur_x1_, x1);
  cur_y1_ = std::min(cur_y1_, y1);
  cur_x2_ = std::max(cur_x2_, x2);
  cur_y2_ = std::max(cur_y2_, y2);
}
void ActingRig::DrawMainCb(lv_event_t *event) {
  auto *self = static_cast<ActingRig *>(lv_event_get_user_data(event));
  if (self != nullptr) {
    self->RenderToLayer(lv_event_get_layer(event));
  }
}
void ActingRig::RenderToLayer(lv_layer_t *layer) const {
  if (layer == nullptr ||
      (used_polygons_ == 0 && used_solids_ == 0 && used_strokes_ == 0)) {
    return;
  }
  if (layer->draw_buf != nullptr &&
      layer->draw_buf->header.cf == LV_COLOR_FORMAT_RGB565) {
    // Flush prior background/eyes draw tasks into this strip buffer so z-order stays intact.
    if (lv_display_t *disp = lv_obj_get_display(root_); disp != nullptr) {
      for (int iter = 0; iter < 512 && layer->draw_task_head != nullptr; ++iter) {
        if (!lv_draw_dispatch_layer(disp, layer))
          break;
      }
    }
    const int32_t cx1 = std::max<int32_t>(layer->buf_area.x1, layer->_clip_area.x1);
    const int32_t cy1 = std::max<int32_t>(layer->buf_area.y1, layer->_clip_area.y1);
    const int32_t cx2 = std::min<int32_t>(layer->buf_area.x2, layer->_clip_area.x2);
    const int32_t cy2 = std::min<int32_t>(layer->buf_area.y2, layer->_clip_area.y2);
    if (cx1 > cx2 || cy1 > cy2)
      return;
    uint8_t *base = layer->draw_buf->data;
    const int32_t stride = static_cast<int32_t>(layer->draw_buf->header.stride);
    const int32_t bx1 = layer->buf_area.x1;
    const int32_t by1 = layer->buf_area.y1;

    for (size_t idx = 0; idx < used_polygons_; ++idx) {
      const auto &p = polygons_[idx];
      if (p.count < 3 || p.x2 < cx1 || p.x1 > cx2 || p.y2 < cy1 || p.y1 > cy2)
        continue;
      const uint16_t col = Rgb888To565(p.color);
      for (uint8_t i = 1; i + 1 < p.count; ++i) {
        FillTriangle565(base, stride, bx1, by1, p.px[0], p.py[0], p.px[i],
                        p.py[i], p.px[i + 1], p.py[i + 1], cx1, cy1, cx2, cy2,
                        col);
      }
    }
    for (size_t idx = 0; idx < used_solids_; ++idx) {
      const auto &s = solids_[idx];
      if (s.x2 < cx1 || s.x1 > cx2 || s.y2 < cy1 || s.y1 > cy2)
        continue;
      FillRoundedRect565(base, stride, bx1, by1, s.x1, s.y1, s.x2, s.y2, s.r,
                         cx1, cy1, cx2, cy2, Rgb888To565(s.color));
    }
    for (size_t idx = 0; idx < used_strokes_; ++idx) {
      const auto &s = strokes_[idx];
      if (s.count < 2 || s.x2 < cx1 || s.x1 > cx2 || s.y2 < cy1 || s.y1 > cy2)
        continue;
      const uint16_t col = Rgb888To565(s.color);
      for (uint8_t i = 0; i + 1 < s.count; ++i) {
        DrawThickLine565(base, stride, bx1, by1, s.px[i], s.py[i], s.px[i + 1],
                         s.py[i + 1], s.width, cx1, cy1, cx2, cy2, col);
      }
    }
    return;
  }

  // Fallback path for non-RGB565 layers (e.g., host simulator)
  const lv_opa_t root_opa = lv_obj_get_style_opa_recursive(root_, LV_PART_MAIN);
  for (size_t idx = 0; idx < used_polygons_; ++idx) {
    const auto &p = polygons_[idx];
    if (p.count < 3)
      continue;
    lv_draw_triangle_dsc_t d;
    lv_draw_triangle_dsc_init(&d);
    d.color = lv_color_hex(p.color);
    d.opa = root_opa;
    for (uint8_t i = 1; i + 1 < p.count; ++i) {
      d.p[0] = {static_cast<lv_value_precise_t>(p.px[0]),
                static_cast<lv_value_precise_t>(p.py[0])};
      d.p[1] = {static_cast<lv_value_precise_t>(p.px[i]),
                static_cast<lv_value_precise_t>(p.py[i])};
      d.p[2] = {static_cast<lv_value_precise_t>(p.px[i + 1]),
                static_cast<lv_value_precise_t>(p.py[i + 1])};
      lv_draw_triangle(layer, &d);
    }
  }
  for (size_t idx = 0; idx < used_solids_; ++idx) {
    const auto &s = solids_[idx];
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = lv_color_hex(s.color);
    d.bg_opa = root_opa;
    d.radius = s.r;
    lv_area_t a{s.x1, s.y1, s.x2, s.y2};
    lv_draw_rect(layer, &d, &a);
  }
  for (size_t idx = 0; idx < used_strokes_; ++idx) {
    const auto &s = strokes_[idx];
    if (s.count < 2)
      continue;
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.color = lv_color_hex(s.color);
    d.width = s.width;
    d.opa = root_opa;
    for (uint8_t i = 0; i + 1 < s.count; ++i) {
      d.p1 = {static_cast<lv_value_precise_t>(s.px[i]),
              static_cast<lv_value_precise_t>(s.py[i])};
      d.p2 = {static_cast<lv_value_precise_t>(s.px[i + 1]),
              static_cast<lv_value_precise_t>(s.py[i + 1])};
      lv_draw_line(layer, &d);
    }
  }
}
void ActingRig::Begin() {
  used_strokes_ = used_solids_ = used_polygons_ = 0;
  diagnostics_ = {};
  cur_x1_ = cur_y1_ = 466;
  cur_x2_ = cur_y2_ = -1;
}
void ActingRig::End() {
  const int16_t ux1 = std::max<int16_t>(0, std::min(prev_x1_, cur_x1_));
  const int16_t uy1 = std::max<int16_t>(0, std::min(prev_y1_, cur_y1_));
  const int16_t ux2 = std::min<int16_t>(465, std::max(prev_x2_, cur_x2_));
  const int16_t uy2 = std::min<int16_t>(465, std::max(prev_y2_, cur_y2_));
  prev_x1_ = cur_x1_;
  prev_y1_ = cur_y1_;
  prev_x2_ = cur_x2_;
  prev_y2_ = cur_y2_;
  if (root_ != nullptr && root_visible_ && ux1 <= ux2 && uy1 <= uy2) {
    lv_area_t dirty{ux1, uy1, ux2, uy2};
    lv_obj_invalidate_area(root_, &dirty);
  }
}
void ActingRig::Poly(std::initializer_list<Point> points, float x, float y,
                     float scale, float angle, bool mirror) {
  if (used_polygons_ >= polygons_.size() || points.size() > 8 || points.size() < 3) {
    overflow_ = true;
    return;
  }
  auto &s = polygons_[used_polygons_++];
  s.count = static_cast<uint8_t>(points.size());
  s.color = dark;
  int16_t bx1 = 466, by1 = 466, bx2 = -1, by2 = -1;
  uint8_t i = 0;
  const float c = std::cos(angle), sn = std::sin(angle);
  for (auto p : points) {
    if (mirror)
      p.x = -p.x;
    const int16_t px = static_cast<int16_t>(std::lround(X(x + scale * (p.x * c - p.y * sn))));
    const int16_t py = static_cast<int16_t>(std::lround(Y(y + scale * (p.x * sn + p.y * c))));
    s.px[i] = px;
    s.py[i] = py;
    bx1 = std::min(bx1, px);
    by1 = std::min(by1, py);
    bx2 = std::max(bx2, px);
    by2 = std::max(by2, py);
    ++i;
  }
  s.x1 = static_cast<int16_t>(bx1 - 1);
  s.y1 = static_cast<int16_t>(by1 - 1);
  s.x2 = static_cast<int16_t>(bx2 + 1);
  s.y2 = static_cast<int16_t>(by2 + 1);
  ExpandDirty(s.x1, s.y1, s.x2, s.y2);
}
void ActingRig::Path(std::initializer_list<Point> points, float x, float y,
                     float scale, float angle, uint32_t color, unsigned width,
                     bool mirror) {
  if (used_strokes_ >= strokes_.size() || points.size() > 36 || points.size() < 2) {
    overflow_ = true;
    return;
  }
  auto &s = strokes_[used_strokes_++];
  s.count = static_cast<uint8_t>(points.size());
  s.color = color;
  s.width = static_cast<uint8_t>(std::clamp<unsigned>(width, 1U, 12U));
  const int16_t pad = static_cast<int16_t>(s.width / 2 + 2);
  int16_t bx1 = 466, by1 = 466, bx2 = -1, by2 = -1;
  const float c = std::cos(angle), si = std::sin(angle);
  uint8_t i = 0;
  for (auto p : points) {
    if (mirror)
      p.x = -p.x;
    const int16_t px = static_cast<int16_t>(std::lround(X(x + scale * (p.x * c - p.y * si))));
    const int16_t py = static_cast<int16_t>(std::lround(Y(y + scale * (p.x * si + p.y * c))));
    s.px[i] = px;
    s.py[i] = py;
    bx1 = std::min(bx1, px);
    by1 = std::min(by1, py);
    bx2 = std::max(bx2, px);
    by2 = std::max(by2, py);
    ++i;
  }
  s.x1 = static_cast<int16_t>(bx1 - pad);
  s.y1 = static_cast<int16_t>(by1 - pad);
  s.x2 = static_cast<int16_t>(bx2 + pad);
  s.y2 = static_cast<int16_t>(by2 + pad);
  ExpandDirty(s.x1, s.y1, s.x2, s.y2);
}
void ActingRig::Ellipse(float x, float y, float rx, float ry, uint32_t color,
                        unsigned width, float angle) {
  if (used_strokes_ >= strokes_.size()) {
    overflow_ = true;
    return;
  }
  auto &s = strokes_[used_strokes_++];
#ifdef ESP_PLATFORM
  constexpr size_t kSegs = 16;
#else
  constexpr size_t kSegs = 32;
#endif
  s.count = static_cast<uint8_t>(kSegs + 1);
  s.color = color;
  s.width = static_cast<uint8_t>(std::clamp<unsigned>(width, 1U, 12U));
  const int16_t pad = static_cast<int16_t>(s.width / 2 + 2);
  int16_t bx1 = 466, by1 = 466, bx2 = -1, by2 = -1;
  const float c = std::cos(angle), sn = std::sin(angle);
  const float step = (2.0f * pi) / static_cast<float>(kSegs);
  for (size_t i = 0; i <= kSegs; ++i) {
    const float a = static_cast<float>(i) * step;
    const float px_f = rx * std::cos(a), py_f = ry * std::sin(a);
    const int16_t px = static_cast<int16_t>(std::lround(X(x + px_f * c - py_f * sn)));
    const int16_t py = static_cast<int16_t>(std::lround(Y(y + px_f * sn + py_f * c)));
    s.px[i] = px;
    s.py[i] = py;
    bx1 = std::min(bx1, px);
    by1 = std::min(by1, py);
    bx2 = std::max(bx2, px);
    by2 = std::max(by2, py);
  }
  s.x1 = static_cast<int16_t>(bx1 - pad);
  s.y1 = static_cast<int16_t>(by1 - pad);
  s.x2 = static_cast<int16_t>(bx2 + pad);
  s.y2 = static_cast<int16_t>(by2 + pad);
  ExpandDirty(s.x1, s.y1, s.x2, s.y2);
}
void ActingRig::Box(float x, float y, float w, float h, uint32_t color,
                    float radius) {
  if (used_solids_ >= solids_.size()) {
    overflow_ = true;
    return;
  }
  auto &s = solids_[used_solids_++];
  const int16_t nx = static_cast<int16_t>(std::lround(X(x - w / 2)));
  const int16_t ny = static_cast<int16_t>(std::lround(Y(y - h / 2)));
  const int16_t nw = static_cast<int16_t>(std::max(1, static_cast<int>(w * stage_scale_)));
  const int16_t nh = static_cast<int16_t>(std::max(1, static_cast<int>(h * stage_scale_)));
  s.x1 = nx;
  s.y1 = ny;
  s.x2 = static_cast<int16_t>(nx + nw - 1);
  s.y2 = static_cast<int16_t>(ny + nh - 1);
  s.r = static_cast<int16_t>(std::max<int>(0, static_cast<int>(radius)));
  s.color = color;
  ExpandDirty(s.x1, s.y1, s.x2, s.y2);
}
void ActingRig::Svg(RigSvgId id, float x, float y, float size, float angle,
                    bool mirror, uint32_t color, float sx, float sy) {
  const auto index = static_cast<size_t>(id);
  diagnostics_.symbols |= uint64_t{1} << index;
  const auto &symbol = kRigSvgSymbols[index];
  const float c = std::cos(angle), sn = std::sin(angle);
  for (size_t j = 0; j < symbol.count; ++j) {
    if (used_strokes_ >= strokes_.size()) {
      overflow_ = true;
      return;
    }
    auto &stroke = strokes_[used_strokes_++];
    const auto &path = symbol.paths[j];
    const uint8_t cnt = static_cast<uint8_t>(std::min<size_t>(path.count, 36));
    stroke.count = cnt;
    stroke.color = color ? color : (path.color ? path.color : cyan);
    stroke.width = static_cast<uint8_t>(std::clamp<unsigned>(path.width, 1U, 12U));
    const int16_t pad = static_cast<int16_t>(stroke.width / 2 + 2);
    int16_t bx1 = 466, by1 = 466, bx2 = -1, by2 = -1;
    for (uint8_t i = 0; i < cnt; ++i) {
      float px_f = path.points[i].x * (size / 1024) * sx,
            py_f = path.points[i].y * (size / 1024) * sy;
      if (mirror)
        px_f = -px_f;
      const int16_t px = static_cast<int16_t>(std::lround(X(x + px_f * c - py_f * sn)));
      const int16_t py = static_cast<int16_t>(std::lround(Y(y + px_f * sn + py_f * c)));
      stroke.px[i] = px;
      stroke.py[i] = py;
      bx1 = std::min(bx1, px);
      by1 = std::min(by1, py);
      bx2 = std::max(bx2, px);
      by2 = std::max(by2, py);
    }
    stroke.x1 = static_cast<int16_t>(bx1 - pad);
    stroke.y1 = static_cast<int16_t>(by1 - pad);
    stroke.x2 = static_cast<int16_t>(bx2 + pad);
    stroke.y2 = static_cast<int16_t>(by2 + pad);
    ExpandDirty(stroke.x1, stroke.y1, stroke.x2, stroke.y2);
  }
}
void ActingRig::PoseHand(float x, float y, float scale, float angle,
                         bool mirror, HandPose pose) {
  static constexpr RigSvgId symbols[] = {
      RigSvgId::kHandOpen,  RigSvgId::kHandFist,     RigSvgId::kHandThumbUp,
      RigSvgId::kHandPoint, RigSvgId::kHandScissors, RigSvgId::kHandPalmUp,
      RigSvgId::kHandClap,  RigSvgId::kHandHandle,   RigSvgId::kHandPinch,
      RigSvgId::kHandType,  RigSvgId::kHandScratch,  RigSvgId::kHandPluck};
  if (!diagnostics_.hands)
    diagnostics_.min_hand_x = diagnostics_.max_hand_x = x;
  else {
    diagnostics_.min_hand_x = std::min(diagnostics_.min_hand_x, x);
    diagnostics_.max_hand_x = std::max(diagnostics_.max_hand_x, x);
  }
  ++diagnostics_.hands;
  diagnostics_.poses |= 1U << static_cast<unsigned>(pose);
  if (pose == HandPose::Type || pose == HandPose::Scratch)
    Poly({{-15, -23}, {13, -23}, {16, -5}, {-16, -5}}, x, y, scale, angle,
         mirror);
  else if (pose == HandPose::PalmUp)
    Poly({{-18, -8}, {19, -8}, {12, 6}, {-11, 6}}, x, y, scale, angle, mirror);
  else
    Poly({{-12, -3}, {13, -3}, {13, 20}, {-11, 21}}, x, y, scale, angle,
         mirror);
  Svg(symbols[static_cast<unsigned>(pose)], x, y, 40 * scale, angle, mirror);
}
void ActingRig::ContactHand(float x, float y, float scale, float angle,
                            bool mirror, HandPose pose) {
  Point contact{0, 0};
  switch (pose) {
  case HandPose::ThumbUp:
    contact = {3, -51};
    break;
  case HandPose::Point:
    contact = {-4, -52};
    break;
  case HandPose::PalmUp:
    contact = {-8, -9};
    break;
  case HandPose::Handle:
    contact = {-7, -8};
    break;
  case HandPose::Pinch:
    contact = {-8, -10};
    break;
  case HandPose::Type:
    contact = {-6, 24};
    break;
  case HandPose::Scratch:
    contact = {-4, 25};
    break;
  case HandPose::Pluck:
    contact = {5, -16};
    break;
  default:
    break;
  }
  if (mirror)
    contact.x = -contact.x;
  const float c = std::cos(angle), sn = std::sin(angle);
  PoseHand(x - scale * (contact.x * c - contact.y * sn),
           y - scale * (contact.x * sn + contact.y * c), scale, angle, mirror,
           pose);
}
void ActingRig::Hand(float x, float y, float scale, float angle, bool right,
                     bool grip) {
  PoseHand(x, y, scale, angle, right, grip ? HandPose::Handle : HandPose::Open);
}
void ActingRig::PetActor(float x, float y, float scale, float t, uint8_t kind) {
  if (kind == 3) {
    Svg(RigSvgId::kFish, x, y, 36 * scale, .04f * std::sin(t * 5), false,
        0x80EAFF);
    return;
  }
  if (kind == 2) {
    Ellipse(x - 15 * scale, y - 10 * scale, 18 * scale,
            (12 + 7 * std::sin(t * 10)) * scale, 0xFF85BB, 2, .3f);
    Ellipse(x + 15 * scale, y - 10 * scale, 18 * scale,
            (12 + 7 * std::sin(t * 10)) * scale, cyan, 2, -.3f);
    Path({{0, -21}, {0, 18}}, x, y, scale, 0, pale, 2);
    return;
  }
  if (kind == 4) {
    Svg(RigSvgId::kRabbit, x,
        y + (13 - 6 * std::max(0.0f, std::sin(t * 6))) * scale, 35 * scale,
        -.04f * std::sin(t * 4), false, 0xFFC7F0);
    return;
  }
  const float bob = 2 * std::sin(t * 7);
  // An articulated body/feet accompanies the pinned Lucide cat/dog SVG head.
  Ellipse(x, y + 12 * scale, 28 * scale, 21 * scale,
          kind == 1 ? 0xFFC88D : cyan, 2);
  for (int i = 0; i < 4; ++i) {
    const float xx = -19 + i * 12.0f, walk = 5 * std::sin(t * 7 + i * pi);
    Path({{xx, 23}, {xx + walk, 39}, {xx + walk + 8, 39}}, x, y, scale, 0,
         kind == 1 ? 0xFFC88D : cyan, 2);
  }
  Path({{-25, 13}, {-38, 5}, {-39, -10}, {-34, -18 + 4 * std::sin(t * 6)}}, x,
       y, scale, 0, kind == 1 ? 0xFFC88D : cyan, 2);
  Svg(kind == 1 ? RigSvgId::kDog : RigSvgId::kCat, x + 19 * scale,
      y + (-14 + bob) * scale, 30 * scale, 0, false,
      kind == 1 ? 0xFFE0AB : 0xA9F5FF);
  Path({{4, 5}, {15, 9}, {30, 5}}, x, y, scale, 0, 0xFF85BB, 2);
}
void ActingRig::Dice(float x, float y, float size, float angle,
                     unsigned result) {
  Svg(RigSvgId::kDice, x, y, size, angle);
  const float s = size / 42, c = std::cos(angle), sn = std::sin(angle);
  auto dot = [&](float px, float py, float r = 2.2f) {
    Ellipse(x + s * (px * c - py * sn), y + s * (px * sn + py * c), r * s,
            2.6f * s, pale, 2, angle);
  };
  // Pips live in the front face plane; 1..6 use standard arrangements.
  const std::array<Point, 7> uv = {{{.30f, .25f},
                                    {.70f, .25f},
                                    {.30f, .75f},
                                    {.70f, .75f},
                                    {.50f, .50f},
                                    {.30f, .50f},
                                    {.70f, .50f}}};
  static constexpr uint8_t masks[] = {0, 16, 9, 25, 15, 31, 111};
  const auto mask = masks[std::max(1U, std::min(6U, result))];
  for (size_t i = 0; i < uv.size(); ++i)
    if (mask & (1U << i))
      dot(-26 + 29 * uv[i].x - 2 * uv[i].y, -20 + 16 * uv[i].x + 40 * uv[i].y);
  dot(-4, -22, 1.7f);
  dot(11, -22, 1.7f);
  dot(21, 5, 2.0f);
}

void ActingRig::Cup(float x, float y, float scale, float angle, float liquid,
                    bool stem) {
  if (stem) {
    Poly({{-30, -22}, {30, -22}, {0, 6}}, x, y, scale, angle);
    Path({{-30, -22}, {30, -22}, {0, 6}, {-30, -22}}, x, y, scale, angle);
    Path({{0, 6}, {0, 31}, {-18, 31}, {18, 31}}, x, y, scale, angle);
    Path({{-23, -16}, {23, -16}}, x, y, scale, angle, pale, 1);
    return;
  }
  Poly({{-28, -24}, {27, -24}, {23, 24}, {-24, 24}}, x, y, scale, angle);
  Path({{-29, -25}, {-25, 24}, {-19, 30}, {17, 30}, {24, 24}, {28, -25}}, x, y,
       scale, angle);
  Path({{28, -16}, {42, -15}, {47, -7}, {45, 7}, {39, 14}, {26, 14}}, x, y,
       scale, angle);
  Path({{-29, -25},
        {-18, -29},
        {15, -29},
        {28, -25},
        {14, -21},
        {-15, -21},
        {-29, -25}},
       x, y, scale, angle, pale, 2);
  if (liquid > 0)
    Path({{-22, 22 - 38 * liquid}, {20, 22 - 38 * liquid}}, x, y, scale, angle,
         0x65CAFF, 2);
}
void ActingRig::Steam(float x, float y, float t) {
  for (int i = 0; i < 3; ++i) {
    const float q = std::fmod(t * .38f + static_cast<float>(i) * .31f, 1.0f);
    const float xx = x + (i - 1) * 16 + 4 * std::sin(q * 8);
    const float yy = y - q * 35;
    Path({{xx, yy}, {xx - 4, yy - 7}, {xx + 3, yy - 15}, {xx, yy - 20}}, 0, 0,
         1, 0, 0x278BA6, 1);
  }
}
void ActingRig::Book(float x, float y, float turn, bool newspaper) {
  Box(x, y + 6, 164, 72, dark, 3);
  Path({{-84, -35},
        {-40, -30},
        {0, -18},
        {42, -30},
        {84, -35},
        {78, 44},
        {42, 48},
        {0, 34},
        {-43, 48},
        {-78, 44},
        {-84, -35}},
       x, y);
  Path({{0, -18}, {0, 34}}, x, y, 1, 0, pale, 2);
  for (int side : {-1, 1})
    for (int i = 0; i < 4; ++i) {
      const float yy = -17 + static_cast<float>(i) * 13;
      Path({{side * 12.0f, yy + 5}, {side * 62.0f, yy - 2}}, x, y, 1, 0,
           0x2E8FA8, 1);
    }
  if (newspaper) {
    Path({{-66, -18}, {-31, -13}, {-29, 13}, {-62, 7}, {-66, -18}}, x, y, 1, 0,
         pale, 1);
  }
  if (turn > 0) {
    const float xx = std::cos(turn * pi) * 70;
    Path({{0, -18},
          {xx, -37 - 18 * std::sin(turn * pi)},
          {xx * .9f, 39},
          {0, 34}},
         x, y, 1, 0, pale, 2);
  }
}
void ActingRig::Keyboard(float x, float y, float t, bool gaming) {
  if (gaming) {
    Box(x, y, 151, 55, dark, 23);
    Path({{-65, -22},
          {-35, -29},
          {-18, -18},
          {18, -18},
          {35, -29},
          {65, -22},
          {78, 20},
          {68, 34},
          {55, 32},
          {32, 10},
          {-32, 10},
          {-55, 32},
          {-68, 34},
          {-78, 20},
          {-65, -22}},
         x, y);
    Path({{-45, -14}, {-45, 4}, {-54, -5}, {-36, -5}}, x, y, 1, 0, pale, 2);
    for (int i = 0; i < 3; ++i)
      Ellipse(x + 41 + i % 2 * 12, y - 11 + i * 8, 3, 3,
              i == static_cast<int>(t * 5) % 3 ? pale : cyan, 2);
  } else {
    Box(x, y, 194, 61, dark, 6);
    Path({{-91, -28}, {91, -28}, {104, 29}, {-104, 29}, {-91, -28}}, x, y);
    for (int row = 0; row < 3; ++row)
      for (int col = 0; col < 8; ++col) {
        const float xx = x - 73 + col * 21.0f, yy = y - 17 + row * 14.0f;
        Path({{xx - 6, yy}, {xx + 6, yy}}, 0, 0, 1, 0,
             ((col + row) % 8 == static_cast<int>(t * 6) % 8) ? pale : 0x2485A5,
             2);
      }
  }
  if (gaming) {
    ContactHand(x - 51, y - 5 + 2 * std::sin(t * 12), .72f, -.25f, false,
                HandPose::Handle);
    ContactHand(x + 51, y - 5 + 2 * std::sin(t * 12 + pi), .72f, .25f, true,
                HandPose::Handle);
  } else {
    ContactHand(x - 47 + 4 * std::sin(t * 4), y - 8 + 3 * std::sin(t * 12),
                .69f, -.10f, false, HandPose::Type);
    ContactHand(x + 47 + 4 * std::sin(t * 4 + pi),
                y - 8 + 3 * std::sin(t * 12 + pi), .69f, .10f, true,
                HandPose::Type);
  }
}
void ActingRig::Fish(float x, float y, float scale, float t) {
  Ellipse(x, y, 30 * scale, 14 * scale, cyan, 2);
  Path({{-27, 0}, {-47, -19}, {-42, 0}, {-47, 19}, {-27, 0}}, x, y, scale,
       .14f * std::sin(t * 9));
  Path({{-5, -13}, {6, -26}, {13, -11}}, x, y, scale);
  Ellipse(x + 16 * scale, y - 3 * scale, 2 * scale, 2 * scale, pale, 2);
  Path({{5, 4}, {12, 10}, {-2, 8}}, x, y, scale, 0, cyan, 1);
}
void ActingRig::Fire(float x, float y, float t, float strength) {
  Path({{-49, 14}, {40, 31}, {46, 23}, {-43, 5}, {-49, 14}}, x, y, 1, 0,
       0x2D7E9C, 3);
  Path({{-40, 29}, {46, 8}, {43, 0}, {-47, 21}, {-40, 29}}, x, y, 1, 0,
       0x2D7E9C, 3);
  if (strength <= 0)
    return;
  const float s = strength * (1 + .06f * std::sin(t * 13));
  Path({{-32, 7},
        {-35, -12},
        {-18, -39},
        {-15, -17},
        {1, -66},
        {13, -31},
        {25, -43},
        {35, -14},
        {30, 6},
        {10, 17},
        {-12, 16},
        {-32, 7}},
       x, y, s, 0, 0xFFBD70, 2);
  Path({{-10, 5}, {-15, -12}, {1, -34}, {8, -11}, {18, -15}, {15, 5}, {-10, 5}},
       x, y, s, 0, 0xFFF1B7, 2);
}
void ActingRig::Star(float x, float y, float size, float a, uint32_t color) {
  Path({{0, -1},
        {.22f, -.28f},
        {.95f, -.31f},
        {.36f, .13f},
        {.59f, .81f},
        {0, .43f},
        {-.59f, .81f},
        {-.36f, .13f},
        {-.95f, -.31f},
        {-.22f, -.28f},
        {0, -1}},
       x, y, size, a, color, 2);
}

// Shared actions compose contact points, hands and props. Scene-specific
// choices live in generated recipe data; no scene names are dispatched in the
// renderer.
float ActingRig::CueU(const char* event,float fallback) const {
  if(!recipe_ || !recipe_->servo)return fallback;
  const auto& plan=*recipe_->servo;
  for(uint16_t i=0;i<plan.count;++i)if(!std::strcmp(plan.cues[i].event,event))
    return static_cast<float>(plan.cues[i].at_ms)/static_cast<float>(plan.duration_ms);
  return fallback;
}

void ActingRig::DrawRecipe(float t, float u,
                           const DeskbotEyes::FaceLayout &face, float &gx,
                           float &gy, float &pan, float &tilt) {
  const auto action = recipe_->action;
  const unsigned variant = recipe_->variant;
  const float enter = ramp(u, 0, .20f), leave = 1 - ramp(u, .80f, 1),
              engage = enter * leave;
  const float beat = std::sin(t * 5), wave = std::sin(t * 7),
              lift = std::sin(pi * u);
  const float y = std::max(340.0f, face.mouth_y + 37);
  const float hy = y + 10;
  const unsigned result =
      inputs_.game_result
          ? inputs_.game_result
          : (action == RigAction::Rps ? 3
                                      : (action == RigAction::Coin ? 1 : 4));
  const bool game = action == RigAction::Coin || action == RigAction::Dice ||
                    action == RigAction::Rps;
  visible(demo_label_, game);
  if (game)
    lv_label_set_text_static(demo_label_,
                             inputs_.game_result ? "RESULT" : "DEMO");
  gy = .35f;
  pan = 4 * std::sin(u * pi * 2) * engage;
  tilt = -2 * engage;
  auto palms = [&](float amount = 1.0f) {
    Hand(160, hy - 22 * amount, .75f, -.25f, false, false);
    Hand(306, hy - 22 * amount, .75f, .25f, true, false);
  };
  auto heart = [&](float x, float yy, float size) {
    Path({{0, 1},
          {-.9f, .15f},
          {-1, -.4f},
          {-.7f, -.75f},
          {-.25f, -.75f},
          {0, -.45f},
          {.25f, -.75f},
          {.7f, -.75f},
          {1, -.4f},
          {.9f, .15f},
          {0, 1}},
         x, yy, size, 0, 0xFF85BB, 3);
  };
  switch (action) {
  case RigAction::Wave:
    Hand(325 - 8 * engage, y - 35 * engage, .88f, .2f + wave * .4f * engage,
         true, false);
    gx = .45f;
    tilt = (variant ? -4 : 4) * engage;
    pan = (variant ? -7 : 7) * engage;
    if (variant && u > .6f)
      Hand(152, y, .6f, -.2f, false, false);
    break;
  case RigAction::Nod:
    tilt = 8 * std::sin(u * pi * 4) * engage;
    PoseHand(310, y + 4, .95f, -.12f, true, HandPose::ThumbUp);
    gx = .25f;
    break;
  case RigAction::Shake:
    pan = 13 * std::sin(u * pi * 4) * engage;
    gx = .35f * std::sin(u * pi * 4);
    break;
  case RigAction::Attend:
    // Listening is visual only, including enter/cancel/exit.
    Hand(351, face.eye_y + 55, .66f, .55f, true, false);
    for (int i = 0; i < 3; ++i) {
      float r = 9 + i * 7 + 2 * std::sin(t * 2 + i);
      Path({{362 + r, face.eye_y - 12},
            {367 + r, face.eye_y},
            {362 + r, face.eye_y + 12}},
           0, 0, 1, 0, 0x67A7C8, 1);
    }
    pan = tilt = 0;
    break;
  case RigAction::Think:
    Hand(257, face.mouth_y + 32 - 12 * engage, .72f, -.65f, true, true);
    gx = variant ? .5f : -.4f;
    tilt = variant ? 4 * engage : -4 * engage;
    for (int i = 0; i < 3; ++i)
      Ellipse(219 + i * 13, y + 25, 2 + 2 * std::sin(t * 3 - i), 2, 0x91C6DD,
              2);
    break;
  case RigAction::Search: {
    Book(233, y + 10, 0);
    const float x = 202 + 45 * std::sin(u * pi * 3), yy = y - 6;
    Ellipse(x, yy, 20, 20, pale, 3);
    Path({{x + 14, yy + 14}, {x + 36, yy + 36}}, 0, 0, 1, 0, cyan, 4);
    Hand(x + 32, yy + 34, .65f, -.7f, true, true);
    gx = (x - 233) / 170;
    if (u > .62f) {
      Star(237, y - 7, 9 * engage, t);
    }
    break;
  }
  case RigAction::Explain:
    for (int i = 0; i < 3; ++i) {
      float x = 173 + i * 60;
      Box(x, y - 4, 27, 25, 0x092E49, 4);
      Path({{x - 13, y - 17},
            {x + 13, y - 17},
            {x + 13, y + 9},
            {x - 13, y + 9},
            {x - 13, y - 17}},
           0, 0, 1, 0, i == phase_ % 3 ? pale : cyan, 2);
      if (i < 2)
        Path({{x + 14, y - 4}, {x + 45, y - 4}}, 0, 0, 1, 0, cyan, 2);
    }
    Hand(177 + 120 * ramp(u, .2f, .7f), y + 37, .65f, -.5f, true, false);
    gx = -.5f + u;
    break;
  case RigAction::Idea:
    Svg(RigSvgId::kBulb, 344, 115, 36 * (.92f + .08f * std::sin(t * 4)), 0,
        false);
    gx = .60f;
    gy = -.75f;
    tilt = 5 * engage;
    break;
  case RigAction::Support:
    if (variant) {
      Hand(164, hy - 28 * engage, .83f, -.45f, false, true);
      Hand(302, hy - 28 * engage, .83f, .45f, true, true);
      tilt = 4 * std::sin(u * pi * 3) * engage;
    } else {
      palms(.5f);
      heart(233, y - 8, 23 * engage);
      tilt = -6 * engage;
    }
    break;
  case RigAction::Joke:
    Hand(157, y - 10, .8f, wave * .2f, false, false);
    Hand(309, y - 10, .8f, -wave * .2f, true, true);
    Star(233, y, 11 + 6 * std::sin(u * pi), t);
    pan = 7 * std::sin(t * 3) * engage;
    break;
  case RigAction::Win: {
    const float contact=CueU("clap.contact.primary",1.70f/4.8f)*duration_ms_*.001f;
    const float clap_phase = std::fmod(t-std::fmod(contact-.26f,.72f)+.72f, .72f);
    const float clap = ramp(clap_phase, .10f, .26f) *
                       (1 - ramp(clap_phase, .40f, .62f)) * engage;
    const float gap = 52 - 32 * clap, yy = y + 33;
    PoseHand(233 - gap, yy, 1.0f, .12f, false, HandPose::Clap);
    PoseHand(233 + gap, yy, 1.0f, -.12f, true, HandPose::Clap);
    if (clap > .80f) {
      const float flash = (clap - .80f) * 5;
      Path({{223, yy - 49}, {219 - 7 * flash, yy - 56 - 5 * flash}}, 0, 0, 1, 0,
           0xFFE69D, 2);
      Path({{233, yy - 51}, {233, yy - 64 - 5 * flash}}, 0, 0, 1, 0, pale, 2);
      Path({{243, yy - 49}, {247 + 7 * flash, yy - 56 - 5 * flash}}, 0, 0, 1, 0,
           0xFFE69D, 2);
    }
    gy = .5f;
    tilt = 3 * clap;
    break;
  }
  case RigAction::Apology:
    Hand(219, y - 18 * engage, .75f, -.25f, false, false);
    Hand(247, y - 18 * engage, .75f, .25f, true, false);
    tilt = -10 * engage;
    gx = 0;
    break;
  case RigAction::Wake:
    Hand(face.left_x, face.eye_y + 32, .65f, -.35f + wave * .08f, false, true);
    Hand(face.right_x, face.eye_y + 32, .65f, .35f - wave * .08f, true, true);
    tilt = -4 + 8 * ramp(u, .3f, .8f);
    if (u > .6f)
      palms(1);
    break;
  case RigAction::Drink: {
    const float yy = y - 30 * lift, x = 240;
    Cup(x, yy, .85f, -.18f * lift, 1 - .65f * u);
    Hand(x - 34, yy + 5, .7f, -.2f, false, true);
    Hand(x + 34, yy + 5, .7f, .2f, true, true);
    tilt = -6 * lift;
    break;
  }
  case RigAction::Stretch:
    Hand(140 - 12 * lift, y - 49 * lift, .82f, -.6f * lift, false, false);
    Hand(326 + 12 * lift, y - 49 * lift, .82f, .6f * lift, true, false);
    pan = 8 * std::sin(u * pi * 4) * engage;
    tilt = 7 * lift;
    break;
  case RigAction::Focus:
    Book(233, y + 10, pulse(u, .3f, .55f));
    Hand(151, y + 28, .68f, -.2f, false, true);
    Hand(315, y + 28, .68f, .2f, true, true);
    Path({{290, y + 25}, {277 + 8 * std::sin(t * 9), y + 5}}, 0, 0, 1, 0, pale,
         2);
    tilt = -5;
    gx = .35f * std::sin(t * 2);
    break;
  case RigAction::Charge:
    Box(230, y, 78, 43, 0x092E49, 7);
    Path({{191, y - 22},
          {269, y - 22},
          {269, y + 22},
          {191, y + 22},
          {191, y - 22}},
         0, 0, 1, 0, cyan, 2);
    Box(274, y, 8, 17, cyan, 2);
    for (int i = 0; i < 4; ++i)
      Box(201 + i * 18, y, 11, 27,
          i < static_cast<int>(1 + 3 * u) ? 0x69FFD2 : 0x16485A, 2);
    Hand(165, y + 7, .65f, -.3f, false, true);
    Path({{169, y + 4}, {184, y + 4}, {184, y + 30}, {234, y + 30}}, 0, 0, 1, 0,
         pale, 2);
    break;
  case RigAction::Weather: {
    WeatherCondition weather = inputs_.weather;
    if (weather == WeatherCondition::kUnknown)
      weather = variant ? WeatherCondition::kSunny : WeatherCondition::kRain;
    const bool sunny = weather == WeatherCondition::kSunny ||
                       weather == WeatherCondition::kHot;
    const bool cloudy = weather == WeatherCondition::kCloudy;
    const bool snow = weather == WeatherCondition::kSnow ||
                      weather == WeatherCondition::kCold;
    if (sunny) {
      const float sunx = 350, suny = 110;
      Ellipse(sunx, suny, 18, 18, 0xFFD584, 3);
      for (int i = 0; i < 8; ++i) {
        float a = i * pi / 4 + t * .12f;
        Path({{sunx + 25 * std::cos(a), suny + 25 * std::sin(a)},
              {sunx + 33 * std::cos(a), suny + 33 * std::sin(a)}},
             0, 0, 1, 0, 0xFFD584, 2);
      }
      const float on = ramp(u, .04f, .26f);
      const float sy =
          face.mouth_y + 45 + (face.eye_y - face.mouth_y - 45) * on;
      if (u < .29f)
        Svg(RigSvgId::kSunglasses, 233, sy, 104, 0, false, 0xA9F5FF);
      if (u < .45f) {
        ContactHand(135, sy - 17, .70f, -.15f, false, HandPose::Pinch);
        ContactHand(331, sy - 17, .70f, .15f, true, HandPose::Pinch);
      } else {
        const float fan = .30f * std::sin(t * 7), fx = 322, fy = y + 12;
        Path({{0, 18},
              {-28, -8},
              {-19, -25},
              {0, -32},
              {19, -25},
              {28, -8},
              {0, 18},
              {0, 37}},
             fx, fy, 1, fan, 0xA9F5FF, 2);
        Path({{-19, -25}, {0, 18}, {0, -32}, {0, 18}, {19, -25}}, fx, fy, 1,
             fan, 0x5CB8D2, 1);
        ContactHand(fx - 30 * std::sin(fan), fy + 30 * std::cos(fan), .65f, fan,
                    true, HandPose::Handle);
      }
      gx = .4f;
      gy = -.35f;
    } else if (!cloudy && !snow) {
      Svg(RigSvgId::kUmbrella, 233, 98, 130, 0, false, 0xA9F5FF);
      Path({{233, 131}, {233, 236}, {237, 242}, {244, 242}}, 0, 0, 1, 0,
           0x79CEDF, 3);
      ContactHand(233, 230, .72f, -.12f, true, HandPose::Handle);
      for (int i = 0; i < 8; ++i) {
        float xx = i < 4 ? 83 + i * 12.0f : 347 + (i - 4) * 12.0f,
              yy = 143 + std::fmod(t * 65 + i * 31, 247.0f);
        Path({{xx, yy}, {xx - 3, yy + 11}}, 0, 0, 1, 0, 0x65BBE6, 2);
      }
      if (weather == WeatherCondition::kStorm)
        Path({{106, 170}, {92, 195}, {107, 195}, {96, 220}}, 0, 0, 1, 0,
             0xFFE69D, 3);
      gx = 0;
      gy = -.65f;
    } else {
      Path({{-49, 13},
            {-50, -2},
            {-34, -13},
            {-22, -28},
            {1, -32},
            {23, -21},
            {37, -15},
            {50, 0},
            {48, 13},
            {-49, 13}},
           233, 110, 1, 0, pale, 2);
      if (snow)
        for (int i = 0; i < 8; ++i) {
          float xx = 90 + i * 40.0f,
                yy = 137 + std::fmod(t * 20 + i * 39, 245.0f);
          if (xx < 120 || xx > 345 || yy > 315)
            Star(xx, yy, 4, t * .2f, 0xC5F8FF);
        }
      gy = -.5f;
    }
    break;
  }
  case RigAction::Coin: {
    const float release=CueU("coin.release",.22f),apex=CueU("coin.apex",.46f),caught=CueU("coin.catch",.70f);
    const float flight = u<apex ? .5f*clamp((u-release)/std::max(.01f,apex-release)) : .5f+.5f*clamp((u-apex)/std::max(.01f,caught-apex));
    const float yy = face.mouth_y + 63 - 40 * std::sin(flight * pi),
                xx = 287 + 9 * std::sin(flight * pi);
    const float spin = std::cos(flight * pi * 10),
                squash = flight > 0 && flight < 1
                             ? std::max(.15f, std::fabs(spin))
                             : 1;
    const bool back = flight > 0 && flight < 1 ? spin < 0 : result == 2;
    Ellipse(xx + 3, yy, 20 * squash, 21, 0xA66C34, 3);
    Svg(back ? RigSvgId::kCoinBack : RigSvgId::kCoin, xx, yy, 25, 0, false,
        0xFFD584, squash);
    if (u < .23f)
      ContactHand(xx, yy + 20, .65f, -.08f, false, HandPose::ThumbUp);
    else if (u > .70f && u < .81f)
      ContactHand(xx, yy + 12, .82f, -.08f, true, HandPose::Handle);
    else
      ContactHand(xx, face.mouth_y + 85, .88f, -.03f, false, HandPose::PalmUp);
    gx = .4f;
    gy = .5f - .35f * std::sin(flight * pi);
    break;
  }
  case RigAction::Dice: {
    const float release=CueU("dice.release",.30f),land=CueU("dice.land",.70f),settled=CueU("dice.settle",.86f);
    const float flight = clamp((u-release)/std::max(.01f,land-release)), arc = std::sin(flight * pi);
    const float shake = (1 - ramp(u, .25f, .31f)) * std::sin(t * 15);
    const float xx = 283 + 7 * shake,
                yy = face.mouth_y + 71 - 28 * arc +
                     (u > land ? 5 * std::fabs(std::sin((u - land) * pi * 9)) *
                                    (1 - ramp(u, land, settled))
                              : 0);
    const float a =
        flight > 0 && flight < 1 ? flight * pi * 3.8f : .12f * shake;
    Dice(xx, yy, 31, a, result);
    if (u < release+.01f || u > land)
      ContactHand(xx + 4, yy + 20, .82f, .12f * shake, true, HandPose::Handle);
    else
      ContactHand(286, face.mouth_y + 95, .88f, 0, false, HandPose::PalmUp);
    gx = .40f;
    gy = .5f - .3f * arc;
    break;
  }
  case RigAction::Rps: {
    const float reveal=CueU("rps.reveal",.27f);
    unsigned choice = (std::max(1U, result) - 1U) % 3;
    if (inputs_.game_result == 0)
      choice = u < .40f ? 0 : (u < .63f ? 1 : 2);
    const auto pose =
        u < reveal ? HandPose::Fist
                 : (choice == 0
                        ? HandPose::Fist
                        : (choice == 1 ? HandPose::Open : HandPose::Scissors));
    const float yy = y + 29 + (u < reveal ? 9 * std::sin(u / reveal * pi * 6-pi*.5f) * (1-ramp(u,reveal*.86f,reveal)) : 0);
    PoseHand(286, yy, 1.0f, -.03f, true, pose);
    gx = .3f;
    gy = .45f;
    break;
  }
  case RigAction::Peek: {
    const float cover = ramp(u, .08f, .25f) * (1 - ramp(u, .52f, .67f));
    Hand(face.left_x - 12, hy + (face.eye_y - hy) * cover, 1.05f, -.2f, false,
         false);
    Hand(face.right_x + 12, hy + (face.eye_y - hy) * cover, 1.05f, .2f, true,
         false);
    pan = 5 * std::sin(t * 2) * cover;
    break;
  }
  case RigAction::Pet: {
    if (variant) {
      const float travel = -40 + u * 600;
      const bool authored = inputs_.pet_kind == 255;
      PetActor(travel, y + 8, .82f, t, authored ? 0 : inputs_.pet_kind);
      PetActor(travel - 87, y + 12, .78f, t + .4f,
               authored ? 1 : inputs_.pet_kind);
      PetActor(travel - 163, y + 10, .76f, t + .8f,
               authored ? 4 : inputs_.pet_kind);
      gx = clamp((travel - 90 - 233) / 190, -.85f, .85f);
      gy = .55f;
      if (u > .78f)
        PoseHand(355, y - 12, .72f, .15f + .34f * std::sin(t * 8), true,
                 HandPose::Open);
      pan = tilt = 0;
    } else {
      const float xx = 174 + 83 * ramp(u, .08f, .6f) + 9 * std::sin(t * 2);
      PetActor(xx, y + 5, .95f, t, inputs_.pet_kind);
      PoseHand(337, y - 10, .80f, .15f + .32f * std::sin(t * 7), true,
               HandPose::Open);
      Ellipse(280 + 25 * std::sin(t * 2), y + 36, 10, 10, 0xFFD584, 2);
      gx = (xx - 233) / 175;
      gy = .5f;
    }
    break;
  }
  case RigAction::Heart: {
    const float release = ramp(u, .28f, .67f);
    PoseHand(face.mouth_x + 46 + 33 * release, face.mouth_y + 27 + 24 * release,
             .78f, -.12f, false, HandPose::PalmUp);
    if (u > .26f)
      heart(233 + 18 * release, face.mouth_y + 69 + 5 * std::sin(t * 2),
            19 + 3 * std::sin(t * 3));
    tilt = 3 * engage;
    break;
  }
  case RigAction::Cool:
    Hand(face.right_x + 22, face.eye_y + 27, .65f, -.4f, true, true);
    pan = -9 * engage;
    tilt = 4 * engage;
    break;
  case RigAction::Fear:
    if (u < .45f) {
      Path({{-16, 12},
            {-18, -4},
            {-8, -21},
            {9, -20},
            {19, -6},
            {16, 12},
            {8, 7},
            {0, 14},
            {-8, 7},
            {-16, 12}},
           343, y - 13, 1, 0, 0xBBA9FF, 2);
      palms(1);
      pan = -10 * engage;
    } else {
      palms(.3f);
      tilt = -3;
    }
    break;
  case RigAction::Silly:
    ContactHand(face.right_x + face.right_width * .5f + 2,
                face.eye_y + 7 + 3 * std::sin(t * 5), .72f, -.22f, true,
                HandPose::Point);
    gx = .5f;
    gy = 0;
    pan = 4 * std::sin(t * 3) * engage;
    break;
  case RigAction::Music: {
    const bool singing = variant >= 10;
    // Only the neck anticipates the vocal. Hands follow the original attacks.
    const bool chorus = singing && recipe_->servo && recipe_->servo->vocal_climax_ms &&
        std::fabs(t - recipe_->servo->vocal_climax_ms * .001f) < 1.25f;
    float accent = 0.0f;
    if (singing && recipe_->servo) {
      for (uint16_t i = 0; i < recipe_->servo->count; ++i) {
        const auto &cue = recipe_->servo->cues[i];
        if (std::strcmp(cue.event, "voice.accent")) continue;
        const float distance = std::fabs(t - (cue.at_ms + recipe_->servo->vocal_lead_ms) * .001f);
        if (distance < .24f) {
          const float envelope = .5f + .5f * std::cos(pi * distance / .24f);
          accent = std::max(accent, envelope);
        }
      }
    }
    const float vocal = std::clamp(inputs_.voice_rms * 5.0f, 0.0f, 1.0f);
    const float pulse = .65f * accent + .35f * vocal;
    const float music = singing ? pulse :
        inputs_.energy > .01f ? std::sin(inputs_.beat_phase * 2 * pi) : beat;
    if (singing && variant != 11 && variant != 12 && variant != 17 && variant != 19) {
      const uint32_t color = variant == 15 ? 0xFF79B8 : variant == 16 ? 0xBB9AFF :
                             variant == 18 ? 0xFFD584 : 0x65E6FF;
      if (variant == 14) {
        // A cappella: 4-phase vocal-harmony conducting synced with song progression.
        if (u < 0.24f) {
          const float alt = std::sin(t * 3.0f) * 6.0f;
          ContactHand(166, y + 8 - 8 * pulse + alt, .76f, -.18f, false, HandPose::Pinch);
          ContactHand(300, y + 8 - 8 * pulse - alt, .76f, .18f, true, HandPose::Pinch);
        } else if (u < 0.54f) {
          const bool beat_fist = std::sin(t * 2.2f) > 0.0f;
          PoseHand(158, y + 8 - 14 * pulse, .80f, -.22f - .10f * pulse, false,
                   beat_fist ? HandPose::Fist : HandPose::Pinch);
          PoseHand(308 + 8 * pulse, y + 2 - 14 * pulse, .82f, .30f + .12f * pulse, true,
                   HandPose::Open);
        } else if (u < 0.82f) {
          const float swell = 10.0f * pulse;
          PoseHand(146 - swell, y - 6 - 14 * pulse, .84f, -.38f - .14f * pulse, false,
                   HandPose::Open);
          PoseHand(320 + swell, y - 6 - 14 * pulse, .84f, .38f + .14f * pulse, true,
                   HandPose::Open);
        } else {
          PoseHand(172, y + 6 - 8 * pulse, .78f, -.18f, false,
                   pulse > 0.5f ? HandPose::Clap : HandPose::Open);
          PoseHand(294, y + 6 - 8 * pulse, .78f, .18f, true,
                   pulse > 0.5f ? HandPose::Clap : HandPose::Open);
        }
        gx = 0.12f * std::sin(t * 1.2f);
      } else {
        // Handheld vocal microphone: a rounded steel mesh capsule, collar
        // and tapered dark grip. The shaft and gripping hand share a position.
        const float mx = face.mouth_x + 34 + 5 * (1-pulse);
        const float my = face.mouth_y + 19 + 4 * (1-pulse);
        const float angle = -.43f;
        const float c = std::cos(angle), sn = std::sin(angle);
        auto point = [&](float x,float yy) { return Point{mx+x*c-yy*sn,my+x*sn+yy*c}; };
        const float length = variant==16 ? 65.f : 48.f;
        const Point base = point(0,length), collar = point(0,14), grip = point(0,variant==16?28:34);
        Path({point(-7,10),point(-6,length-5),point(-4,length+1),point(4,length+1),point(6,length-5),point(7,10)},0,0,1,0,color,2);
        Path({collar,base},0,0,1,0,0x223849,10);
        Path({point(-5,13),point(-4,length-5)},0,0,1,0,0xA0C4D5,1);
        Ellipse(mx,my,13,16,0x324A5B,8,angle);
        Ellipse(mx,my,15,18,color,2,angle);
        for (int k=-2;k<=2;++k) {
          const float yy=5.0f*k;
          const float half=11.0f*std::sqrt(1-yy*yy/256.0f);
          Path({point(-half,yy),point(half,yy)},0,0,1,0,0xC9E5EB,1);
        }
        for(int k=-1;k<=1;++k)
          Path({point(k*5,-12),point(k*5,12)},0,0,1,0,0x719AAA,1);
        Path({point(-9,14),point(9,14)},0,0,1,0,color,3);
        ContactHand(grip.x,grip.y,.86f,angle,true,HandPose::Handle);
        if (variant == 16) {
          // Ballad cover: intimate one-hand chest gesture on intro, then two hands on mic.
          if (u < 0.35f) {
            PoseHand(156, y + 10 - 8 * pulse, .76f, -.22f, false, HandPose::Open);
          } else {
            const Point support=point(0,56);
            ContactHand(support.x-3,support.y+2,.66f,.65f,false,HandPose::Handle);
          }
        } else if (variant == 15) {
          // Rap: stage Point on verses, hype Fist pump mid-verse, Open crowd hype on climax accents.
          if (chorus && pulse > 0.45f) {
            PoseHand(146, y - 6 - 14 * pulse, .86f, -.26f - .12f * pulse, false, HandPose::Open);
          } else if (u >= 0.38f && u < 0.65f) {
            PoseHand(148 + 8 * pulse, y + 2 - 14 * pulse, .86f, -.18f - .14f * pulse, false, HandPose::Fist);
          } else {
            PoseHand(147+14*pulse,y+17-10*pulse,.88f,1.35f+.2f*pulse,false,HandPose::Point);
          }
        } else if (variant == 18) {
          // Jazz: thumb/index finger snap on verses, ThumbUp/Open flourish on chorus.
          if (u >= 0.50f && u < 0.78f) {
            PoseHand(154 + 6 * pulse, y + 4 - 14 * pulse, .82f, -.24f, false,
                     pulse > 0.48f ? HandPose::Open : HandPose::ThumbUp);
          } else {
            ContactHand(160+7*pulse,y+16-17*pulse,.84f,.40f,false,HandPose::Pinch);
          }
        } else {
          // Pop Singer (variant 10): dynamic wave -> beat-pump fist/thumbup -> celebratory V-sign/open.
          if (u < 0.28f) {
            PoseHand(152 + 6 * std::sin(t * 3.0f), y + 4 - 12 * pulse, .78f,
                     -.26f - .14f * pulse, false, HandPose::Open);
          } else if (u < 0.68f) {
            const bool thumb_up = (static_cast<int>(t * 0.65f) % 2) == 1;
            PoseHand(150, y + (thumb_up ? 4.0f : 2.0f) - (thumb_up ? 14.0f : 16.0f) * pulse,
                     .80f, thumb_up ? -.18f : (-.20f - .18f * pulse), false,
                     thumb_up ? HandPose::ThumbUp : HandPose::Fist);
          } else {
            PoseHand(146, y - 4 - 14 * pulse, .82f, -.32f - .12f * pulse, false,
                     pulse > 0.45f ? HandPose::Open : HandPose::Scissors);
          }
        }
      }
      if (variant != 14) {
        gx = variant == 15 ? .12f*pulse : variant == 18 ? -.10f*pulse : .14f*std::sin(t*1.4f);
      }
    } else if (variant == 19) {
      // Solid-body electric guitar with double cutaway, pickups, bridge,
      // fretted neck and six strings, all in a single rotated coordinate frame.
      const float cx=225, cy=y+24, angle=-.48f;
      const float c=std::cos(angle), sn=std::sin(angle);
      auto point=[&](float x,float yy){return Point{cx+x*c-yy*sn,cy+x*sn+yy*c};};
      Path({{-4,-13},{-15,-30},{-30,-28},{-37,-18},{-57,-25},{-70,-16},
            {-73,1},{-66,20},{-50,28},{-31,25},{-17,15},{-3,25},{7,20},
            {2,9},{-7,6},{-7,-5},{-4,-13}},cx,cy,1,angle,0xFF547C,3);
      Path({{-9,-7},{78,-7},{78,7},{-9,7}},cx,cy,1,angle,0xF3C58E,2);
      Path({{78,-7},{88,-13},{103,-10},{104,9},{89,13},{78,7}},cx,cy,1,angle,0xFF547C,3);
      for(int k=0;k<7;++k) {
        const float xx=7+9*k;
        Path({{xx,-7},{xx,7}},cx,cy,1,angle,0x7695A8,1);
      }
      for(int k=0;k<2;++k) {
        const float xx=-41+17*k;
        Path({{xx-4,-12},{xx+4,-12},{xx+4,12},{xx-4,12},{xx-4,-12}},cx,cy,1,angle,0xE5EDF2,2);
      }
      Path({{-49,-11},{-49,11}},cx,cy,1,angle,0xC3DAE5,3);
      for(int k=0;k<6;++k) {
        const float yy=-5+2*k;
        Path({{-49,yy},{98,yy}},cx,cy,1,angle,0xB5CFDA,1);
      }
      const float solo = chorus ? (12.0f * pulse) : 0.0f;
      const Point knob=point(-43,19), fret=point(43+5*pulse+solo,0), pick=point(-31,7-14*pulse);
      Ellipse(knob.x,knob.y,4,4,0xFFB759,2);
      ContactHand(fret.x,fret.y,.85f,angle,true,HandPose::Handle);
      ContactHand(pick.x,pick.y,.85f,angle+.25f*pulse,false,HandPose::Pluck);
    } else if (variant == 1 || variant==11 || variant==17) {
      Svg(RigSvgId::kGuitar, 236, y + 17, 70, 0, false, variant==17?0x8DFFAE:0xFFD584);
      Ellipse(222, y + 31, 10, 10, 0x9CDDEA, 2);
      for (int i = 0; i < 4; ++i)
        Path({{203 + i * 2.2f, y + 56}, {282 + i * 1.1f, y - 26}}, 0, 0, 1, 0,
             0xB5CFDA, 1);
      const float solo = (singing && u > 0.45f && u < 0.80f) ? (8.0f * std::sin(t * 2.0f)) : 0.0f;
      ContactHand(267 + solo * 0.4f, y - 7 - solo * 0.5f + (singing?3*pulse:2*std::sin(t*2)), singing?.72f:.62f, -.20f, true,
                  HandPose::Handle);
      ContactHand(221 + 4 * music, y + 32 + (singing?-11:7) * music, singing?.72f:.60f, .32f * music, false,
                  HandPose::Pluck);
    } else if (variant == 2 || variant == 12) {
      Box(233, y + 12, 188, 63, dark, 7);
      Path({{-94, -19}, {94, -19}, {94, 43}, {-94, 43}, {-94, -19}}, 233, y, 1,
           0, cyan, 2);
      for (int side : {-1, 1}) {
        const float dx = 233 + side * 51.0f;
        Ellipse(dx, y + 10, 30, 23, side < 0 ? cyan : 0xFF85BB, 2);
        Ellipse(dx, y + 10, 21, 16, 0x4C839F, 1);
        Ellipse(dx, y + 10, 6, 5, pale, 2);
        const float a = music * .7f * side;
        Path({{dx + 11 * std::cos(a), y + 10 + 9 * std::sin(a)},
              {dx + 25 * std::cos(a), y + 10 + 19 * std::sin(a)}},
             0, 0, 1, 0, pale, 2);
      }
      Path({{222, y - 4},
            {244, y - 4},
            {244, y + 31},
            {222, y + 31},
            {222, y - 4}},
           0, 0, 1, 0, 0x406B85, 1);
      Box(233 + 7 * music, y + 24, 8, 6, 0xFFCD75, 2);
      if (chorus && pulse > 0.42f) {
        // EDM drop climax: hands up celebration!
        PoseHand(150, y - 16 - 14 * pulse, .84f, -.32f, false, HandPose::Open);
        PoseHand(316, y - 16 - 14 * pulse, .84f, .32f, true, HandPose::Open);
      } else {
        ContactHand(284 + 10 * music, y + 9, .72f, -.18f * music, true,
                    HandPose::Scratch);
        ContactHand(233 + 7 * music, y + 24, .62f, .12f, false, HandPose::Pinch);
      }
    } else if (variant == 3)
      Keyboard(233, y + 3, t, false);
    else {
      Path({{151, face.eye_y + 32},
            {145, face.eye_y - 30},
            {165, face.eye_y - 70},
            {233, face.eye_y - 88},
            {300, face.eye_y - 70},
            {319, face.eye_y - 30},
            {314, face.eye_y + 32}},
           0, 0, 1, 0, cyan, 3);
      Hand(169, y + 7 + music * 5, .65f, -.3f, false, true);
      Hand(298, y + 7 - music * 5, .65f, .3f, true, true);
    }
    pan = (variant == 0 ? 3 : 9) * music;
    tilt = 2 * music;
    break;
  }
  case RigAction::Gift: {
    float yy = y - 13 * engage;
    Box(233, yy, variant ? 84 : 55, variant ? 53 : 69,
        variant ? 0x143F54 : 0x5E203F, 5);
    Path({{233, yy - 34}, {233, yy + 33}}, 0, 0, 1, 0, 0xFFD584, 3);
    if (variant) {
      Path({{191, yy - 10}, {275, yy - 10}}, 0, 0, 1, 0, 0xFF85BB, 3);
      Path({{191, yy - 28 - 20 * ramp(u, .4f, .65f)},
            {275, yy - 28 - 20 * ramp(u, .4f, .65f)}},
           0, 0, 1, 0, pale, 5);
      if (u > .55f)
        Star(233, yy - 50, 18 * ramp(u, .5f, .7f), t * .3f, 0xFFD584);
    } else {
      Star(233, yy - 5, 12, 0, 0xFFD584);
    }
    Hand(variant ? 174 : 190, yy + 20, .7f, -.3f, false, true);
    Hand(variant ? 292 : 276, yy + 20, .7f, .3f, true, true);
    tilt = -4 * engage;
    break;
  }
  case RigAction::Lantern: {
    const float xx = 250 + 10 * std::sin(t * 2),
                yy = y + 14 + 4 * std::sin(t * 2);
    Svg(RigSvgId::kLanternStar, xx, yy, 48, .06f * std::sin(t * 2));
    Path({{184, yy - 48}, {xx, yy - 75}, {xx, yy - 45}}, 0, 0, 1, 0, pale, 2);
    ContactHand(184, yy - 48, .74f, -.4f, false, HandPose::Handle);
    gx = .25f;
    gy = .5f;
    break;
  }
  case RigAction::Pumpkin: {
    Svg(RigSvgId::kPumpkin, 233, y + 16, 66, 0, false);
    Svg(RigSvgId::kBat, 137, 112, 36, .10f * std::sin(t * 2), false, 0xBFA9FF,
        1, .7f + .3f * std::sin(t * 8));
    Svg(RigSvgId::kBat, 334, 124, 29, -.13f * std::sin(t * 2), true, 0xBFA9FF,
        1, .7f + .3f * std::sin(t * 8 + pi));
    Svg(RigSvgId::kGhost, 104 + 5 * std::sin(t), y - 3 + 8 * std::sin(t * 2),
        28, 0, false, 0xD6F4FF);
    ContactHand(182, y + 43, .62f, -.1f, false, HandPose::PalmUp);
    ContactHand(285, y + 43, .62f, .1f, true, HandPose::PalmUp);
    gy = .35f;
    break;
  }
  case RigAction::Actor:
    break;
  }
}

ActingRig::Motion ActingRig::Tick(uint32_t elapsed, DeskbotEyes &eyes,
                                  bool quiet, bool speaking) {
  Motion motion{};
  if (!IsActive())
    return motion;
  // Geometry uses the native render cadence; ScenarioEngine samples the servo
  // track independently from the same authored elapsed time.
#ifdef ESP_PLATFORM
  constexpr uint32_t render_period = 16;
#else
  constexpr uint32_t render_period = 16;
#endif
  if (last_render_ms_ && elapsed >= last_render_ms_ &&
      elapsed - last_render_ms_ < render_period)
    return motion;
  last_render_ms_ = elapsed;
  const float u = clamp(static_cast<float>(elapsed) / duration_ms_);
  const bool actor = recipe_->action == RigAction::Actor;
  const float t = actor ? u * 48.0f : elapsed * .001f;
  const auto &face = eyes.GetFaceLayout();
  stage_scale_ = actor ? .70f : 1.0f;
  stage_y_ =
      actor ? std::max(315.0f, face.mouth_y + 18) - 300 * stage_scale_ : 0;

  const uint8_t root_opa = static_cast<uint8_t>(255 * ramp(u, 0, .08f) * (1 - ramp(u, .90f, 1)));
#ifdef ESP_PLATFORM
  const bool show = (root_opa >= 16);
  if (show != root_visible_) {
    visible(root_, show);
    root_visible_ = show;
  }
#else
  lv_obj_set_style_opa(root_, static_cast<lv_opa_t>(root_opa), 0);
#endif
  float gx = 0, gy = -.2f, pan = 0, tilt = 0;
  EmotionId emotion = EmotionId::kNeutral;
  if (actor && !quiet && !speaking)
    eyes.SetMouthOverride(KawaiiMouthType::kNone, false);
  Begin();
  const float settle = ramp(t, 44, 47);
  const float active = 1 - settle;
  phase_ = static_cast<unsigned>(std::min(7.0f, std::floor(t / 6)));
  if (actor)
    visible(demo_label_, false);
  if (!actor) {
    phase_ = static_cast<unsigned>(std::min(3.0f, std::floor(u * 4)));
    DrawRecipe(t, u, face, gx, gy, pan, tilt);
  } else if (t <= 44)
    switch (kind_) {
    case 0: { // breakfast: lift -> contact -> sip -> lower -> bite -> tea
      const float cycle = std::fmod(std::max(0.0f, t - 2), 13.0f);
      const bool eating = t > 17 && t < 29;
      const float lift =
          eating ? 0 : ramp(cycle, 1, 3) * (1 - ramp(cycle, 8, 10));
      const float sip = eating ? 0 : pulse(cycle, 3, 7);
      const float x = 245 + 34 * (1 - lift), y = 350 - 54 * lift;
      const float a = -.34f * sip, c = std::cos(a), sn = std::sin(a);
      Cup(x, y, 1.05f, a, 1 - .65f * clamp((t - 5) / 33));
      if (!eating)
        Hand(x - 36 * c - 3 * sn, y - 36 * sn + 3 * c, .8f, a - .2f, false,
             true);
      Hand(x + 39 * c - 3 * sn, y + 39 * sn + 3 * c, .8f, a + .2f, true, true);
      Steam(x, y - 40, t);
      gx = (x - 233) / 180;
      gy = .45f;
      if (lift > .7f) {
        emotion = EmotionId::kDelicious;
        tilt = -7 * sip;
      }
      if (eating) {
        const float bite = pulse(std::fmod(t - 17, 5.0f), .5f, 3.5f);
        const float fy = 366 - 69 * bite;
        Path({{-27, -12},
              {24, -12},
              {30, 5},
              {18, 18},
              {-20, 18},
              {-29, 3},
              {-27, -12}},
             171, fy, 1, 0, 0xFFC883, 2);
        Hand(150, fy + 17, .74f, -.8f, false, true);
        gx = -.3f;
      }
      pan = 3 * std::sin(t * .7f);
      break;
    }
    case 1: { // bartender: glass stays put; bottle rim meets the pouring stream
      if (t > 34) {
        const float lift = ramp(t, 34, 38);
        const float yy = 346 - 42 * lift;
        Cup(245, yy, 1.15f, 0, .7f, true);
        Hand(202, yy + 13, .76f, -.15f, false, true);
        Hand(286, yy, .76f, .15f, true, true);
        emotion = EmotionId::kHappy;
        gy = .25f;
        tilt = -3 * lift;
        break;
      }
      const float q = std::fmod(t, 9.0f);
      const float pour = ramp(q, 1.5f, 3) * (1 - ramp(q, 6, 7.5f));
      Cup(245, 346, 1.15f, 0, .5f, true);
      const float bx = 179 + 33 * pour, by = 316 - 54 * pour, a = .85f * pour;
      Poly({{-18, -21}, {18, -21}, {20, 26}, {-20, 26}}, bx, by, 1, a);
      Poly({{-13, -43}, {9, -43}, {9, -25}, {-13, -25}}, bx, by, 1, a);
      Path({{-13, -30},
            {-13, -43},
            {9, -43},
            {9, -30},
            {18, -21},
            {20, 26},
            {-20, 26},
            {-18, -21},
            {-13, -30}},
           bx, by, 1, a);
      Hand(bx - 12, by + 13, .75f, -.6f + a, false, true);
      Hand(286, 346, .76f, .3f, true, true);
      if (pour > .4f) {
        const float mx = bx - 2 * std::cos(a) + 43 * std::sin(a),
                    my = by - 2 * std::sin(a) - 43 * std::cos(a);
        Path({{mx, my}, {239, 304}, {245, 321}}, 0, 0, 1, 0, pale, 2);
      }
      if (q > 3 && q < 5.5f) {
        emotion = EmotionId::kConfident;
      }
      gx = .25f * std::sin(t * .8f);
      gy = .35f;
      pan = -8 * pour;
      tilt = -3 * pour;
      break;
    }
    case 2: { // fishing: cast, wait, load the rod, tug, catch, present and
              // release
      const float cast = ramp(t, 2, 5),
                  tug = ramp(t, 12, 14) * (1 - ramp(t, 22, 25));
      const float angle = -.65f + 1.05f * cast - .25f * tug * std::sin(t * 5);
      const float rx = 191, ry = 333;
      const float tipx = rx + 8 * std::cos(angle) + 127 * std::sin(angle),
                  tipy = ry + 8 * std::sin(angle) - 127 * std::cos(angle);
      Path({{0, 25}, {0, -75}, {8, -127}}, rx, ry, 1, angle, cyan, 3);
      Hand(rx, ry, .83f, angle, false, true);
      Hand(rx + 30, ry + 17, .7f, .1f, true, true);
      const float fy = t < 22 ? 373 : 373 - 103 * ramp(t, 22, 26);
      Path({{tipx, tipy}, {tipx + 26, fy - 19}, {tipx + 26, fy}}, 0, 0, 1, 0,
           0x54A2CA, 1);
      Ellipse(tipx + 26, fy, 7, 3, cyan, 1);
      if (t > 22) {
        const float fly = ramp(t, 36, 42);
        Fish(tipx + 40 + fly * 130, fy + 19 + 30 * fly, .75f, t);
        emotion = EmotionId::kHappy;
      } else if (t > 12) {
        emotion = EmotionId::kConfident;
      }
      gy = .55f;
      gx = (tipx - 233) / 160;
      pan = clamp((tipx - 233) / 6, -18, 18);
      tilt = 9 * tug - 4 * cast;
      break;
    }
    case 3: { // camping: rub palms, kindle, warm, roast, share
      const float fire = ramp(t, 7, 11);
      Fire(233, 365, t, fire);
      if (t < 10) {
        const float rub = std::sin(t * 12) * 10;
        Hand(215 + rub, 316, .85f, -.25f, false, true);
        Hand(252 - rub, 316, .85f, .25f, true, true);
      } else if (t < 26) {
        Hand(168 + 4 * std::sin(t * 2), 317, .9f, .5f, false, false);
        Hand(299 - 4 * std::sin(t * 2), 317, .9f, -.5f, true, false);
        gy = .5f;
      } else {
        const float bite = pulse(std::fmod(t - 26, 7.0f), 2, 5);
        Path({{165, 349}, {280, 307 - 20 * bite}}, 0, 0, 1, 0, 0xAFD9E4, 2);
        Box(262, 313 - 20 * bite, 28, 17, 0xFFC383, 5);
        Hand(170, 348, .78f, -.5f, false, true);
        Steam(239, 313, t);
        emotion = EmotionId::kDelicious;
      }
      tilt = -4 + 3 * std::sin(t * .9f);
      pan = 6 * std::sin(t * .6f);
      break;
    }
    case 4: { // gaming: tension comes from eyes, fingers, and neck, not an icon
      const float pause = ramp(t, 28, 29) * (1 - ramp(t, 34, 35));
      const float lean = (1 - pause) * std::sin(t * 1.5f);
      Keyboard(233 + lean * 9, 337 + 3 * std::sin(t * 7), t, true);
      gx = lean * .65f;
      gy = .25f;
      pan = lean * 14;
      tilt = -3 + 2 * std::sin(t * 2);
      emotion = EmotionId::kConfident;
      if (pause > .5f) {
        gx = -.8f;
        pan = -16;
        emotion = EmotionId::kEmbarrassed;
      }
      if (t > 36) {
        Star(233, 308, 16 + .8f * std::sin(t * 9));
        emotion = EmotionId::kHappy;
      }
      break;
    }
    case 5: {
      if (t < 23) {
        const float q = std::fmod(t, 7.5f);
        const float turn = pulse(q, 5.3f, 7.1f);
        Book(233, 335, turn, t > 13);
        Hand(147, 353, .68f, -.2f, false, true);
        Hand(319, 351 - 20 * turn, .68f, .2f, true, true);
        gx = .55f * std::sin(t * 2);
        gy = .5f;
        tilt = -6;
      } else {
        Keyboard(233, 344, t, false);
        gy = .5f;
        gx = .3f * std::sin(t * 3);
        pan = 4 * std::sin(t);
        tilt = -4;
        emotion = EmotionId::kThinking;
      }
      break;
    }
    case 6: {
      Box(199, 319, 103, 108, 0x0E3C50, 3);
      Path({{147, 264}, {250, 264}, {250, 373}, {147, 373}, {147, 264}}, 0, 0);
      Path({{173, 374}, {164, 393}, {226, 393}, {220, 374}}, 0, 0, 1, 0,
           0x467C94, 2);
      Ellipse(306, 351, 31, 24, cyan, 2);
      for (int i = 0; i < 4; ++i)
        Ellipse(289 + i * 11, 345 + (i % 2) * 12, 3, 3,
                i == 0 ? 0xFF8DA1 : cyan, 2);
      const std::array<Point, 11> art = {{{198, 289},
                                          {204, 308},
                                          {224, 308},
                                          {208, 320},
                                          {214, 338},
                                          {198, 328},
                                          {182, 338},
                                          {188, 320},
                                          {172, 308},
                                          {192, 308},
                                          {198, 289}}};
      const float progress = clamp((t - 3) / 10) * 10;
      float bx = 290, by = 338;
      for (size_t i = 0; i < 10; ++i) {
        const float q = clamp(progress - static_cast<float>(i));
        if (q <= 0)
          break;
        const Point end = {art[i].x + (art[i + 1].x - art[i].x) * q,
                           art[i].y + (art[i + 1].y - art[i].y) * q};
        Path({art[i], end}, 0, 0, 1, 0, 0x6CE7FF, 2);
        bx = end.x;
        by = end.y;
      }
      const std::array<Point, 5> hills = {
          {{164, 348}, {179, 329}, {195, 344}, {215, 323}, {235, 349}}};
      const float landscape = clamp((t - 14) / 8) * 4;
      for (size_t i = 0; i < 4; ++i) {
        const float q = clamp(landscape - static_cast<float>(i));
        if (q <= 0)
          break;
        const Point end = {hills[i].x + (hills[i + 1].x - hills[i].x) * q,
                           hills[i].y + (hills[i + 1].y - hills[i].y) * q};
        Path({hills[i], end}, 0, 0, 1, 0, 0x6CE7FF, 2);
        bx = end.x;
        by = end.y;
      }
      if (t > 23) {
        bx = 266 + 6 * std::sin(t);
        by = 303 + 3 * std::sin(t * .8f);
      }
      Path({{bx + 5, by + 4}, {bx + 49, by + 38}}, 0, 0, 1, 0, 0xFFD39A, 3);
      Path({{bx, by}, {bx + 9, by + 3}, {bx + 5, by + 8}, {bx, by}}, 0, 0, 1, 0,
           pale, 2);
      ContactHand(bx + 27, by + 21, .72f, .08f, false, HandPose::Pinch);
      ContactHand(330, 353, .64f, .12f, true, HandPose::Handle);
      gx = clamp((bx - 233) / 180, -.6f, .3f);
      gy = .4f;
      pan = -8 + 4 * std::sin(t * .8f);
      tilt = -3;
      if (t > 34) {
        Star(301, 281, 11, t);
        emotion = EmotionId::kConfident;
      }
      break;
    }
    case 7: {
      gy = .3f;
      if (t < 10 || t > 38) {
        const float bubble = 8 + 13 * (.5f + .5f * std::sin(t * 1.7f));
        Ellipse(233, 225, bubble, bubble, 0x368AAA, 1);
        tilt = -5;
        emotion = EmotionId::kSleepy;
      } else if (t < 17) {
        gx = -.65f;
        pan = -14;
        emotion = EmotionId::kAngry;
      } else if (t < 28) {
        Hand(166, 313, .95f + .12f * std::sin(t * 4), -.18f, false, false);
        Hand(300, 313, .95f + .12f * std::sin(t * 4), .18f, true, false);
        tilt = 5;
      } else {
        Hand(167, 263, .76f, -.3f, false, true);
        Hand(295, 263, .76f, .3f, true, true);
        tilt = -4;
      }
      break;
    }
    case 8: {
      const float lift = ramp(t, 1, 4);
      const float y = 390 - 53 * lift;
      Box(233, y, 140, 63, 0x144154, 10);
      Ellipse(233, y - 29, 70, 15, pale, 2);
      Path({{-70, -28}, {-70, 27}, {-53, 32}, {54, 32}, {70, 26}, {70, -28}},
           233, y, 1, 0, 0xE1F7FF, 2);
      for (int i = 0; i < 5; ++i) {
        const float xx = 182 + i * 25;
        Path({{xx, y - 29},
              {xx, y - 12},
              {xx + 7, y - 8},
              {xx + 13, y - 15},
              {xx + 13, y - 28}},
             0, 0, 1, 0, 0x83D9E9, 3);
      }
      Hand(148, y + 9, .78f, -.15f, false, true);
      Hand(317, y + 9, .78f, .15f, true, true);
      for (int i = -1; i <= 1; ++i) {
        const float xx = 233 + i * 30.0f;
        Path({{xx, y - 30}, {xx, y - 61}}, 0, 0, 1, 0, 0xEFDBFF, 3);
        if (t > 6 && t < 24) {
          const float flick = std::sin(t * 10 + i) * 2;
          Path({{xx, y - 65},
                {xx - 4, y - 72},
                {xx + flick, y - 83},
                {xx + 5, y - 72},
                {xx, y - 65}},
               0, 0, 1, 0, 0xFFD28A, 2);
        }
      }
      if (t > 21 && t < 25) {
        if (!quiet && !speaking)
          eyes.SetMouthOverride(KawaiiMouthType::kSurprisedO, true);
        tilt = -8;
      }
      if (t > 25) {
        for (int i = 0; i < 7; ++i) {
          const float a = i * pi / 3.5f + t * .2f;
          Star(233 + 130 * std::cos(a), 233 + 112 * std::sin(a),
               4 + 2 * std::sin(t * 3 + i), a, i % 2 ? cyan : 0xFFD28A);
        }
        emotion = EmotionId::kHappy;
      }
      gy = .4f;
      pan = 2 * std::sin(t * .8f);
      break;
    }
    case 9: {
      const float flourish = std::sin(t * 1.8f);
      const float wx = 300 + 23 * flourish, wy = 315 - 35 * std::cos(t * 1.8f);
      Hand(wx + 21, wy + 34, .78f, -.6f, true, true);
      Path({{wx + 20, wy + 32}, {wx - 18, wy - 45}}, 0, 0, 1, 0, cyan, 3);
      Star(wx - 18, wy - 45, 7, t, pale);
      Hand(166, 341, .85f, .2f, false, false);
      const float balloon = ramp(t, 13, 19) * (1 - ramp(t, 30, 31));
      if (balloon > .01f) {
        Box(216, 304, 71 * balloon, 89 * balloon, 0xF27A8D, 45);
        Path({{216, 345}, {208, 362}, {219, 379}, {214, 395}}, 0, 0, 1, 0, pale,
             1);
        gx = -.3f;
      }
      if (t > 30 && t < 33) {
        for (int i = 0; i < 6; ++i)
          Star(216 + 70 * std::cos(i * pi / 3), 305 + 60 * std::sin(i * pi / 3),
               5, t);
        emotion = EmotionId::kSurprised;
      } else if (t > 34) {
        Star(214, 313, 38, .2f);
        emotion = EmotionId::kHappy;
      }
      gy = .2f;
      pan = 6 * flourish;
      tilt = 3 * std::cos(t * 1.2f);
      break;
    }
    default:
      break;
    }
  if (!quiet) {
    if (actor && !speaking)
      eyes.SetEmotion(emotion);
    eyes.SetGazeTarget(gx * active, gy * active, true);
  }
  const int blink_mark = static_cast<int>((t + .6f) / 4.7f);
  if (blink_mark != last_blink_) {
    if (!quiet && last_blink_ >= 0 && !(actor && kind_ == 7))
      eyes.TriggerBlink();
    last_blink_ = blink_mark;
  }
  // Servo is sampled from the generated authored plan by ScenarioEngine, not
  // from this renderer's cadence. Geometry, eyes and servo share elapsed time.
  End();
  return motion;
}
} // namespace deskbot
