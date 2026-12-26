#pragma once
#include "deskbot_eyes.h"
#include "deskbot_rig_registry.h"
#include "deskbot_rig_svg.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>

namespace deskbot {

// A preallocated vector stage. Both the ESP32 board and native simulator use
// this exact rig; performances do not substitute prerecorded eyes for the live
// face.
class ActingRig {
public:
  struct Motion {
    bool issue = false;
    float pan = 0, tilt = 0;
    uint16_t duration_ms = 850;
  };
  bool Init(lv_obj_t *foreground);
  struct Inputs {
    WeatherCondition weather = WeatherCondition::kUnknown;
    uint8_t pet_kind = 255; // authored cast; explicit 0 cat, 1 dog, 2
                            // butterfly, 3 fish, 4 rabbit
    float beat_phase = 0, energy = 0, voice_rms = 0;
    uint8_t game_result =
        0; // 0 means demo; coin 1/2, dice 1..6, RPS 1=rock/2=paper/3=scissors
  };
  bool Start(const char *name, uint32_t duration_ms = 48000);
  void SetInputs(const Inputs &inputs) { inputs_ = inputs; }
  void Stop(DeskbotEyes *eyes);
  Motion Tick(uint32_t elapsed_ms, DeskbotEyes &eyes, bool quiet = false,
              bool speaking = false);
  bool IsActive() const { return kind_ >= 0; }
  enum class HandPose : uint8_t {
    Open,
    Fist,
    ThumbUp,
    Point,
    Scissors,
    PalmUp,
    Clap,
    Handle,
    Pinch,
    Type,
    Scratch,
    Pluck
  };
  struct Diagnostics {
    uint8_t hands = 0;
    uint32_t poses = 0;
    uint64_t symbols = 0;
    float min_hand_x = 0, max_hand_x = 0;
  };
  const Diagnostics &GetDiagnostics() const { return diagnostics_; }
  bool IsMotionless() const {
    return recipe_ && recipe_->action == RigAction::Pet &&
           recipe_->variant == 1;
  }
  bool HasOverflow() const { return overflow_; }
  unsigned Phase() const { return phase_; }
  static constexpr size_t Count() { return kLibrarySceneCount; }
  static const char *Name(size_t index);
  static const char *Title(size_t index);

private:
  struct Point {
    float x, y;
  };
  struct Stroke {
    std::array<int16_t, 36> px{};
    std::array<int16_t, 36> py{};
    int16_t x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    uint32_t color = 0;
    uint8_t count = 0;
    uint8_t width = 2;
  };
  struct Solid {
    int16_t x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    int16_t r = 0;
    uint32_t color = 0;
  };
  struct Polygon {
    std::array<int16_t, 8> px{};
    std::array<int16_t, 8> py{};
    int16_t x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    uint32_t color = 0x073A50;
    uint8_t count = 0;
  };
  static constexpr size_t kStrokes = 72;
  static constexpr size_t kSolids = 20;
  std::array<Stroke, kStrokes> strokes_{};
  std::array<Solid, kSolids> solids_{};
  std::array<Polygon, 16> polygons_{};
  lv_obj_t *root_ = nullptr;
  lv_obj_t *demo_label_ = nullptr;
  size_t used_strokes_ = 0, used_solids_ = 0, used_polygons_ = 0;
  int16_t cur_x1_ = 466, cur_y1_ = 466, cur_x2_ = -1, cur_y2_ = -1;
  int16_t prev_x1_ = 466, prev_y1_ = 466, prev_x2_ = -1, prev_y2_ = -1;
  bool root_visible_ = false;
  const RigRecipe *recipe_ = nullptr;
  Inputs inputs_{};
  uint32_t duration_ms_ = 48000;
  float stage_y_ = 0, stage_scale_ = 1;
  void ExpandDirty(int16_t x1, int16_t y1, int16_t x2, int16_t y2);
  static void DrawMainCb(lv_event_t *event);
  void RenderToLayer(lv_layer_t *layer) const;
  float CueU(const char* event,float fallback) const;
  void DrawRecipe(float t, float u, const DeskbotEyes::FaceLayout &face,
                  float &gx, float &gy, float &pan, float &tilt);
  float X(float x) const { return 233 + (x - 233) * stage_scale_; }
  float Y(float y) const { return stage_y_ + y * stage_scale_; }
  int kind_ = -1, last_head_ = -1, last_blink_ = -1;
  unsigned phase_ = 0;
  uint32_t last_render_ms_ = 0;
  bool overflow_ = false;
  Diagnostics diagnostics_{};
  void Begin();
  void End();
  void Path(std::initializer_list<Point> points, float x = 0, float y = 0,
            float scale = 1, float angle = 0, uint32_t color = 0x26D9FF,
            unsigned width = 2, bool mirror = false);
  void Ellipse(float x, float y, float rx, float ry, uint32_t color = 0x26D9FF,
               unsigned width = 2, float angle = 0);
  void Box(float x, float y, float w, float h, uint32_t color = 0x073A50,
           float radius = 5);
  void Poly(std::initializer_list<Point> points, float x, float y,
            float scale = 1, float angle = 0, bool mirror = false);
  void Svg(RigSvgId id, float x, float y, float size, float angle = 0,
           bool mirror = false, uint32_t color = 0, float sx = 1, float sy = 1);
  void PoseHand(float x, float y, float scale, float angle, bool mirror,
                HandPose pose);
  void ContactHand(float x, float y, float scale, float angle, bool mirror,
                   HandPose pose);
  void PetActor(float x, float y, float scale, float t, uint8_t kind);
  void Dice(float x, float y, float size, float angle, unsigned result);
  void Hand(float x, float y, float scale, float angle, bool right, bool grip);
  void Cup(float x, float y, float scale, float angle, float liquid,
           bool stem = false);
  void Steam(float x, float y, float t);
  void Book(float x, float y, float turn, bool newspaper = false);
  void Keyboard(float x, float y, float t, bool gaming = false);
  void Fish(float x, float y, float scale, float t);
  void Fire(float x, float y, float t, float strength);
  void Star(float x, float y, float size, float angle = 0,
            uint32_t color = 0x96F5FF);
};
} // namespace deskbot
