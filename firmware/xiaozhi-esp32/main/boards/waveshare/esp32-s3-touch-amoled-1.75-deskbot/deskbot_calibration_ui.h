#pragma once
#include "deskbot_manual_calibration.h"
#include "deskbot_wifi_ui_types.h"
#include <cstdio>

namespace deskbot_fw {
inline void CalibrationGuide(const ManualCalibration& m, deskbot::ImuLiveSnapshot& out) {
    using M = ManualCalibration;
    out.can_confirm = m.Ready();
    out.action = "Ghi góc";
    std::snprintf(out.measurement, sizeof(out.measurement), "Ngang %.1f°   Dọc %.1f°", m.yaw, m.pitch);
    switch (m.stage) {
        case M::Idle:
            out.action = nullptr;
            break;
        case M::Sleep:
            out.instruction = "Nemo đã thả lỏng cổ.\nĐưa đầu về giữa rồi cúi nhẹ.\nGiữ yên và bấm Hiệu chuẩn.";
            out.action = "Hiệu chuẩn";
            std::snprintf(out.measurement, sizeof(out.measurement), "Góc cúi %.1f°", m.pitch);
            break;
        case M::Sampling:
            out.instruction = "Đang đo tư thế ngủ.\nGiữ yên đầu và đế.";
            out.action = "Đang đo";
            out.calibrating = true;
            std::snprintf(out.measurement, sizeof(out.measurement), "%d / 50 mẫu", m.SampleCount());
            out.can_confirm = false;
            break;
        case M::Saved:
            out.instruction = "Đã lưu tư thế ngủ.\nChọn Servo để đặt giới hạn\nhoặc thả tay rồi đóng.";
            out.action = nullptr;
            break;
        case M::Center:
            out.instruction = m.pan ? "Đã giữ góc xoay ngang.\nĐưa đầu về giữa, nhìn thẳng.\nBấm Ghi tâm để đo góc dọc." :
                                      "1/5 · Đặt đầu ở giữa\nGiữ đế, chỉnh đầu nhìn thẳng.\nKhi nút sáng, bấm Ghi tâm.";
            out.action = "Ghi tâm";
            break;
        case M::Left:
            out.instruction = "2/5 · Xoay sang trái\nGiữ đầu ngang, xoay ít nhất 10°.\nKhông cố xoay nếu thấy nặng.";
            break;
        case M::Right:
            out.instruction = "3/5 · Xoay sang phải\nQua giữa, xoay thêm ít nhất 10°.\nGiữ đầu ngang rồi ghi góc.";
            break;
        case M::Recenter:
        case M::Return:
            out.instruction = "Đưa đầu về giữa\nĐưa cả hai góc về gần 0° (±4°).\nGiữ yên để tự chuyển bước.";
            out.action = "Tiếp tục";
            break;
        case M::Down:
            out.instruction = "4/5 · Cúi đầu nhẹ\nGiữ đầu ở giữa, cúi ít nhất 8°.\nKhông cố cúi nếu thấy nặng.";
            break;
        case M::Up:
            out.instruction = "5/5 · Ngẩng đầu\nQua giữa, ngẩng ít nhất 8°.\nGiữ yên rồi ghi góc.";
            break;
        case M::Review:
        case M::Done:
            out.instruction = m.stage == M::Done ? "Đã lưu giới hạn.\nThả tay trước khi đóng." :
                                                    "Đây là góc xoay và gật đề xuất.\nBấm Lưu để dùng các góc này.\nBấm Đóng để hủy.";
            out.action = m.stage == M::Done ? nullptr : "Lưu";
            std::snprintf(out.measurement, sizeof(out.measurement), "±%.1f°   -%.1f° / +%.1f°",
                          m.pan/10., m.down/10., m.up/10.);
            break;
        case M::Retry:
            out.instruction = m.pan ? "Đã giữ góc xoay ngang.\nĐưa đầu về giữa để đo lại\nphần cúi và ngẩng." :
                (m.timed_out ? "Tạm dừng để tránh lệch góc.\nĐưa đầu về giữa rồi đo lại." :
                               "Nemo mất mốc chuyển động.\nĐặt đế cố định, đưa đầu\nvề giữa rồi đo lại.");
            out.action = "Đo lại";
            break;
        case M::Failed:
            out.instruction = "Chưa xác nhận được dữ liệu.\nThả tay, đóng và mở lại IMU.";
            out.action = "Lỗi lưu";
            out.can_confirm = false;
            break;
    }
    if (m.stage >= M::Left && m.stage <= M::Return) {
        std::snprintf(out.measurement, sizeof(out.measurement), "Ngang %.1f°   Dọc %.1f°   ·   %ds",
                      m.yaw, m.pitch, m.SecondsLeft());
        if (!m.stable) out.hint = "Giữ yên một chút";
        else if (m.Ready()) out.hint = (m.stage == M::Recenter || m.stage == M::Return) ?
            "Đã về giữa" : "Bấm Ghi góc";
        else if (m.stage == M::Left || m.stage == M::Right)
            out.hint = std::fabs(m.pitch) > 6 ? "Giữ đầu ngang (±6°)" : "Kiểm tra hướng xoay";
        else if (m.stage == M::Down || m.stage == M::Up)
            out.hint = std::fabs(m.yaw) > 5 ? "Đưa ngang về 0°" : "Kiểm tra góc dọc";
        else out.hint = "Đưa đầu về giữa";
    }
}
} // namespace deskbot_fw
