# Nemo Voice Studio v1.1 — Handoff P3 Web Nemo và App Nemo

P2A nền tảng ở commit `c1d36eb`. P2B đưa quy trình Admin vào tab **Giọng nói** của Dashboard hiện có. P3 có thể xây và kiểm thử UI owner với dữ liệu local. Staging tách biệt và nghiệm thu P1B hardware vẫn là gate trước mở rộng pilot.

## API dành cho P3

| API owner dùng JWT | Hợp đồng |
| --- | --- |
| `GET /api/v1/voice/presets` | Chỉ preset đã publish. Mỗi mẫu có ID, revision, label, voice, locale, persona và profile DSP. `preview` nếu có là thiết lập nghe thử đã lưu bởi Admin. |
| `GET /api/v1/devices/:id/voice-config/studio` | `config_version`, override, Desired và Applied. Applied có thể là `null`. Coi ACK hiện hành khi `is_current` và hash trùng Desired. |
| `PATCH /api/v1/devices/:id/voice-config/studio` | Gửi `expected_config_version` và trường thay đổi trong `sound_preset_id`, `pinned_revision`, `dsp_override`. Khi `409`, đọc lại và cho người dùng chọn trước khi ghi lại. |
| `POST /api/v1/devices/:id/voice-config/studio/preview` | Body `{ "pitch": 0, "formant": 1 }` cho Raw. Body `{}` dùng cấu hình preview mặc định của profile. Kết quả `audio/wav`, private/no-store. `202` đang render, `404` chưa có mẫu, `429` hết quota. |
| GET/PUT `/api/v1/devices/:id/voice-config` | Giữ cho client cũ. Dùng cùng `config_version`. |

Hiển thị **Pending** khi thiếu ACK hoặc hash khác Desired, **Degraded** khi ACK hiện hành báo degrade, và **Applied** khi ACK hiện hành báo applied. Khi đổi robot, xóa trạng thái đang hiển thị và hủy request đang chờ. Cấu hình dùng từ đầu phiên kế tiếp.

## Phạm vi render và vận hành

- Admin dùng cookie/Cloudflare Access. Owner dùng JWT và API owner. Draft và raw key thuộc phạm vi Admin. Đừng ghi token, raw key hay dữ liệu audio vào log.
- Preview dùng PCM cache ở R2. Admin thử pitch/formant qua Gateway và EQ low/high trên trình duyệt. Preset lưu thiết lập nghe thử riêng với DSP hội thoại. EQ bên trình duyệt chỉ tác động đến B. Zephyr B realtime giữ cấu hình đã duyệt và allowlist, Sadachbia giữ bypass.
- Config môi trường cần D1, private R2 (`VOICE_STUDIO_PREVIEWS` hoặc `SD_STAGING`), native worker và `VOICE_STUDIO_PREVIEW_URL` riêng. Khởi tạo preset và nạp WAV bằng Admin trong môi trường thử. Duy trì client fallback cho thiết bị ở XiaoZhi.
- Với P3, ưu tiên picker preset đã publish, trạng thái ACK, A/B từ cache, xử lý hết quota/mất quyền/reconnect, rồi kiểm tra đồng nhất Web và App. Chạy ca hai owner/hai robot, stale write, đổi chủ và rollback trước beta.
