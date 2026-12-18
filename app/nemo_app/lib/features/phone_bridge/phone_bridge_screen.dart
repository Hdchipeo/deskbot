import 'package:flutter/cupertino.dart';
import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/models/nemo_models.dart';
import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';

class PhoneBridgeScreen extends ConsumerWidget {
  const PhoneBridgeScreen({super.key});

  static const List<(String id, String label, Color color)> _apps = [
    ('facebook', 'Facebook', Color(0xFF1877F2)),
    ('messenger', 'Messenger', Color(0xFF00B2FF)),
    ('zalo', 'Zalo', Color(0xFF0068FF)),
    ('telegram', 'Telegram', Color(0xFF26A5E4)),
    ('instagram', 'Instagram', Color(0xFFE4405F)),
    ('tiktok', 'TikTok', Color(0xFFFF0050)),
    ('gmail', 'Gmail', Color(0xFFEA4335)),
    ('sms', 'SMS', Color(0xFF34C759)),
    ('phone', 'Cuộc gọi', Color(0xFF30D158)),
  ];

  @override
  Widget build(BuildContext context, WidgetRef ref) {
    final st = ref.watch(phoneBridgeControllerProvider);
    final ctrl = ref.read(phoneBridgeControllerProvider.notifier);
    final devState = ref.watch(deviceControllerProvider);
    final telemetry = devState.telemetry;
    final bleEnabled = telemetry['ble_ios_enabled'] != false;
    final bleConnected = telemetry['ble_ios_connected'] == true;
    final ancsReady = telemetry['ble_ancs_ready'] == true;
    final amsReady = telemetry['ble_ams_ready'] == true;
    final advName = (telemetry['ble_adv_name'] ?? 'Deskbot-Nemo').toString();

    return Scaffold(
      backgroundColor: NemoTheme.surfaceSoft,
      appBar: AppBar(title: Text('Thông báo & nhạc · ${devState.activeDeviceId ?? '—'}')),
      body: ListView(
        padding: const EdgeInsets.all(16),
        children: [
          if (kIsWeb || defaultTargetPlatform == TargetPlatform.iOS) ...[
            Card(
              child: Padding(
                padding: const EdgeInsets.all(18),
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Row(
                      children: [
                        Text('KẾT NỐI BLUETOOTH IPHONE', style: NemoTheme.eyebrowStyle()),
                        const Spacer(),
                        Container(
                          padding: const EdgeInsets.symmetric(horizontal: 9, vertical: 4),
                          decoration: BoxDecoration(
                            color: bleConnected ? NemoTheme.goodSoft : NemoTheme.accentSoft,
                            borderRadius: BorderRadius.circular(999),
                          ),
                          child: Text(
                            bleConnected ? 'Đã kết nối' : 'Sẵn sàng ghép đôi',
                            style: TextStyle(
                              fontSize: 11,
                              fontWeight: FontWeight.w700,
                              color: bleConnected ? NemoTheme.good : NemoTheme.accentDeep,
                            ),
                          ),
                        ),
                      ],
                    ),
                    const SizedBox(height: 8),
                    SwitchListTile(
                      contentPadding: EdgeInsets.zero,
                      title: const Text(
                        'Đồng bộ trực tiếp với iPhone',
                        style: TextStyle(fontWeight: FontWeight.w700),
                      ),
                      subtitle: Text(
                        'Tên Bluetooth: $advName · Thông báo: ${ancsReady ? "Sẵn sàng" : "Chờ"} · Nhạc: ${amsReady ? "Sẵn sàng" : "Chờ"}',
                        style: const TextStyle(color: NemoTheme.inkMuted, fontSize: 12),
                      ),
                      value: bleEnabled,
                      onChanged: (v) => ctrl.setBleIosConfig(enabled: v),
                    ),
                    const SizedBox(height: 6),
                    const Text(
                      '1. Mở Cài đặt → Bluetooth trên iPhone.\n'
                      '2. Chọn thiết bị "Deskbot-Nemo" và bấm Ghép nối.\n'
                      '3. Bấm chữ (i) cạnh Deskbot-Nemo → bật "Chia sẻ thông báo hệ thống".',
                      style: TextStyle(color: NemoTheme.inkMuted, fontSize: 12, height: 1.45),
                    ),
                    const SizedBox(height: 12),
                    Wrap(
                      spacing: 8,
                      runSpacing: 8,
                      children: [
                        if (!kIsWeb && defaultTargetPlatform == TargetPlatform.iOS)
                          FilledButton.icon(
                            onPressed: ctrl.openIosBluetoothSettings,
                            icon: const Icon(CupertinoIcons.bluetooth, size: 17),
                            label: const Text('Mở Cài đặt Bluetooth'),
                          ),
                        OutlinedButton.icon(
                          onPressed: () async {
                            await ctrl.setBleIosConfig(clearBonds: true);
                            if (context.mounted) {
                              ScaffoldMessenger.of(context).showSnackBar(
                                const SnackBar(
                                  content: Text('Đã xóa ghép nối Bluetooth cũ trên Deskbot'),
                                ),
                              );
                            }
                          },
                          icon: const Icon(CupertinoIcons.trash, size: 16),
                          label: const Text('Xóa ghép nối iPhone cũ'),
                        ),
                      ],
                    ),
                  ],
                ),
              ),
            ),
            const SizedBox(height: 12),
          ],
          Card(
            child: Padding(
              padding: const EdgeInsets.all(18),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  Text('THÔNG BÁO ĐẨY', style: NemoTheme.eyebrowStyle()),
                  SwitchListTile(
                    contentPadding: EdgeInsets.zero,
                    title: const Text('Hiển thị thông báo lên Deskbot', style: TextStyle(fontWeight: FontWeight.w700)),
                    subtitle: const Text('Zalo, Messenger, Facebook và nhiều ứng dụng khác'),
                    value: st.notifyEnabled,
                    onChanged: ctrl.setNotifyEnabled,
                  ),
                  SwitchListTile(
                    contentPadding: EdgeInsets.zero,
                    title: const Text('Che nội dung chứa mã OTP'),
                    value: st.hideOtp,
                    onChanged: ctrl.setHideOtp,
                  ),
                  if (!kIsWeb && defaultTargetPlatform == TargetPlatform.android)
                    Padding(
                      padding: const EdgeInsets.only(bottom: 12),
                      child: OutlinedButton.icon(
                        onPressed: ctrl.openAndroidNotificationAccess,
                        icon: const Icon(CupertinoIcons.bell_fill, size: 17),
                        label: const Text('Cấp quyền đọc thông báo (Notification Access)'),
                      ),
                    ),
                  const Text('Ứng dụng được phép hiển thị:', style: TextStyle(fontWeight: FontWeight.w600)),
                  const SizedBox(height: 8),
                  Wrap(
                    spacing: 8,
                    runSpacing: 8,
                    children: _apps.map((a) {
                      final (id, label, color) = a;
                      final selected = st.allowedApps.contains(id);
                      return FilterChip(
                        avatar: CircleAvatar(backgroundColor: color, radius: 7),
                        label: Text(label),
                        selected: selected,
                        onSelected: (v) => ctrl.toggleApp(id, v),
                      );
                    }).toList(),
                  ),
                  const SizedBox(height: 14),
                  Wrap(
                    spacing: 8,
                    runSpacing: 8,
                    children: [
                      OutlinedButton(
                        onPressed: () => ctrl.pushNotification(
                          NotifyPayload(
                            appId: 'zalo',
                            sender: 'Minh Tâm',
                            body: 'Tối nay 8h họp dự án Nemo nhé!',
                            tsMs: DateTime.now().millisecondsSinceEpoch,
                          ),
                        ),
                        child: const Text('Thử Zalo'),
                      ),
                      OutlinedButton(
                        onPressed: () => ctrl.pushNotification(
                          NotifyPayload(
                            appId: 'messenger',
                            sender: 'Messenger',
                            body: 'Bạn vừa nhận được 1 tin nhắn mới',
                            tsMs: DateTime.now().millisecondsSinceEpoch,
                          ),
                        ),
                        child: const Text('Thử Messenger'),
                      ),
                      OutlinedButton(
                        onPressed: () => ctrl.pushNotification(
                          NotifyPayload(
                            appId: 'facebook',
                            sender: 'Facebook',
                            body: 'Có người vừa bình luận bài viết của bạn',
                            tsMs: DateTime.now().millisecondsSinceEpoch,
                          ),
                        ),
                        child: const Text('Thử Facebook'),
                      ),
                    ],
                  ),
                ],
              ),
            ),
          ),
          const SizedBox(height: 12),
          Container(
            padding: const EdgeInsets.all(18),
            decoration: BoxDecoration(
              color: NemoTheme.obsidian,
              borderRadius: BorderRadius.circular(24),
            ),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text(
                  'TRÌNH PHÁT NHẠC ĐỒNG BỘ',
                  style: NemoTheme.eyebrowStyle(dark: true, color: NemoTheme.accentHover),
                ),
                SwitchListTile(
                  contentPadding: EdgeInsets.zero,
                  title: const Text(
                    'Đồng bộ màn hình nhạc điện thoại',
                    style: TextStyle(color: Colors.white, fontWeight: FontWeight.w700),
                  ),
                  subtitle: const Text(
                    'Apple Music, Spotify, YouTube Music, Zing MP3',
                    style: TextStyle(color: Color(0xFFA1A1AA), fontSize: 12),
                  ),
                  value: st.mediaSyncEnabled,
                  onChanged: ctrl.setMediaSyncEnabled,
                ),
                if (st.lastMedia != null)
                  Padding(
                    padding: const EdgeInsets.only(bottom: 8),
                    child: Text(
                      '${st.lastMedia!.title} · ${st.lastMedia!.artist} (${st.lastMedia!.state})',
                      style: const TextStyle(color: Color(0xFF4ADE80), fontSize: 12.5),
                    ),
                  ),
                if (st.lastControlAction != null)
                  Padding(
                    padding: const EdgeInsets.only(bottom: 10),
                    child: Text(
                      'Cảm ứng từ Deskbot: ${st.lastControlAction}',
                      style: NemoTheme.monoStyle(size: 11.5, color: NemoTheme.accentHover),
                    ),
                  ),
                Row(
                  children: [
                    Expanded(
                      child: OutlinedButton.icon(
                        style: studioDarkCardButtonStyle(primary: true),
                        onPressed: () => ctrl.pushMediaSync(
                          MediaSyncPayload(
                            state: 'playing',
                            source: 'SPOTIFY',
                            title: 'Nơi Này Có Anh',
                            artist: 'Sơn Tùng M-TP',
                            durationMs: 260000,
                            positionMs: 42000,
                            tsMs: DateTime.now().millisecondsSinceEpoch,
                            accentRgb: '0x1DB954',
                          ),
                        ),
                        icon: const Icon(CupertinoIcons.music_note_2, size: 17),
                        label: const Text('Thử màn hình nhạc'),
                      ),
                    ),
                    const SizedBox(width: 8),
                    OutlinedButton(
                      style: studioDarkCardButtonStyle(),
                      onPressed: () => ctrl.pushMediaSync(
                        MediaSyncPayload(
                          state: 'stopped',
                          source: 'SPOTIFY',
                          title: '',
                          artist: '',
                          durationMs: 0,
                          positionMs: 0,
                          tsMs: DateTime.now().millisecondsSinceEpoch,
                        ),
                      ),
                      child: const Text('Đóng'),
                    ),
                  ],
                ),
              ],
            ),
          ),
        ],
      ),
    );
  }
}
