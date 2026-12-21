#pragma once

// Runtime screen/touch/IMU orientation persisted in NVS (deskbot_cfg/orient).
//
// Why runtime: the PCB+panel can be mounted at any quarter turn inside the shell.
// One firmware image must serve every board, so the mount angle lives in NVS and can
// be changed live (drawer or MCP) without reflashing.
//
// Convention: display_deg = clockwise rotation applied to the rendered image relative
// to CO5300 native GRAM (MADCTL=0). Legacy builds used 180.
// imu_deg = in-plane quarter-turn compensation applied to QMI8658 X/Y before body-frame
// remap. Normally equal to display_deg (IMU and panel share the PCB) but kept separate
// so a sign mismatch can be corrected in the field without a rebuild.

#include <atomic>
#include <cstdint>
#include <esp_lcd_panel_ops.h>

namespace deskbot_fw {

struct OrientationConfig {
    uint16_t magic;        // kOrientMagic, guards against stale/foreign blobs
    uint16_t display_deg;  // 0/90/180/270
    uint16_t imu_deg;      // 0/90/180/270
    uint16_t pending_rest; // Formerly reserved (zero). One requires manual calibration.
};

constexpr uint16_t kOrientMagic = 0x0D17;
// Factory default for this fleet: legacy 180 rotated 90 deg counter-clockwise.
constexpr uint16_t kDefaultDisplayDeg = 90;

bool IsValidQuarterTurn(int deg);
OrientationConfig LoadOrientationFromNvs();          // validated; falls back to defaults
bool SaveOrientationToNvs(const OrientationConfig& cfg);
void InitializeNativePanel(esp_lcd_panel_handle_t panel);

// IMU compensation read in the IMU task; atomic so the MCP thread can change it live.
extern std::atomic<uint16_t> g_imu_rotation_deg;
void RotateImuXY(float& x, float& y, uint16_t deg);

} // namespace deskbot_fw
