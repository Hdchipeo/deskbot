import 'package:flutter/cupertino.dart';
import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';
import '../customize/lyrics_panel.dart';

class PhoneBridgeScreen extends ConsumerWidget {
  const PhoneBridgeScreen({super.key});

  static const apps = {
    'facebook': 'Facebook',
    'messenger': 'Messenger',
    'zalo': 'Zalo',
    'telegram': 'Telegram',
    'instagram': 'Instagram',
    'tiktok': 'TikTok',
    'gmail': 'Gmail',
    'sms': 'Tin nhắn (SMS / iMessage)',
    'phone': 'Cuộc gọi',
    'spotify': 'Spotify',
    'soundcloud': 'SoundCloud',
    'youtube_music': 'YouTube Music',
    'youtube': 'YouTube',
    'shopee': 'Shopee',
    'lazada': 'Lazada',
    'outlook': 'Outlook',
    'bambu_handy': 'Bambu Handy',
    'github': 'GitHub',
    'gemini': 'Gemini',
    'chatgpt': 'ChatGPT',
    'grab': 'Grab',
    'techcombank': 'Techcombank',
    'teams': 'Teams',
    'momo': 'MoMo',
  };

  @override
  Widget build(BuildContext context, WidgetRef ref) {
    final st = ref.watch(phoneBridgeControllerProvider);
    final ctrl = ref.read(phoneBridgeControllerProvider.notifier);
    final device = ref.watch(deviceControllerProvider);
    final t = device.telemetry;
    final ios = defaultTargetPlatform == TargetPlatform.iOS && !kIsWeb;
    final android = defaultTargetPlatform == TargetPlatform.android && !kIsWeb;
    final connected = device.ready && t['ble_ios_connected'] == true;
    Future<void> changeBle(
        {bool? enabled, bool? hideOtp, bool? clearBonds}) async {
      final ok = await ctrl.setBleIosConfig(
          enabled: enabled, hideOtp: hideOtp, clearBonds: clearBonds);
      if (context.mounted && !ok)
        ScaffoldMessenger.of(context).showSnackBar(
            const SnackBar(content: Text('Chưa xác nhận thay đổi')));
    }

    return Scaffold(
      backgroundColor: NemoTheme.surfaceSoft,
      appBar: AppBar(title: const Text('Thông báo & nhạc')),
      body: ListView(padding: const EdgeInsets.all(16), children: [
        if (ios || kIsWeb)
          Card(
              child: Padding(
                  padding: const EdgeInsets.all(16),
                  child: Column(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    children: [
                      Row(children: [
                        const Icon(CupertinoIcons.bluetooth,
                            color: NemoTheme.accent),
                        const SizedBox(width: 8),
                        const Expanded(
                            child: Text('iPhone',
                                style: TextStyle(
                                    fontSize: 18,
                                    fontWeight: FontWeight.w700))),
                        Text(
                            connected
                                ? 'Đã kết nối'
                                : !device.ready
                                    ? 'Chưa xác định'
                                    : 'Chưa kết nối',
                            style: TextStyle(
                                color: connected
                                    ? NemoTheme.good
                                    : NemoTheme.inkMuted,
                                fontWeight: FontWeight.w600)),
                      ]),
                      SwitchListTile(
                          contentPadding: EdgeInsets.zero,
                          title: const Text('Bluetooth'),
                          value: device.ready && t['ble_ios_enabled'] != false,
                          onChanged: device.ready
                              ? (value) => changeBle(enabled: value)
                              : null),
                      ListTile(
                          contentPadding: EdgeInsets.zero,
                          leading: const Icon(CupertinoIcons.bell),
                          title: const Text('Thông báo'),
                          trailing: Text(
                              connected && t['ble_ancs_ready'] == true
                                  ? 'Sẵn sàng'
                                  : 'Chưa sẵn sàng')),
                      ListTile(
                          contentPadding: EdgeInsets.zero,
                          leading: const Icon(CupertinoIcons.music_note_2),
                          title: const Text('Nhạc'),
                          trailing: Text(connected && t['ble_ams_ready'] == true
                              ? 'Sẵn sàng'
                              : 'Chưa sẵn sàng')),
                      SwitchListTile(
                          contentPadding: EdgeInsets.zero,
                          title: const Text('Ẩn mã OTP'),
                          value: t['ble_hide_otp'] != false,
                          onChanged: device.ready
                              ? (value) => changeBle(hideOtp: value)
                              : null),
                      if (!connected)
                        Text(
                            'Ghép nối ${t['ble_adv_name'] ?? 'Deskbot-Nemo'} trong Cài đặt Bluetooth.'),
                      if (ios)
                        TextButton.icon(
                            onPressed: ctrl.openIosBluetoothSettings,
                            icon: const Icon(CupertinoIcons.settings),
                            label: const Text('Cài đặt iPhone')),
                      ExpansionTile(
                          tilePadding: EdgeInsets.zero,
                          title: const Text('Quản lý ghép nối'),
                          children: [
                            const Text(
                                'Bật chia sẻ thông báo hệ thống trong cài đặt Bluetooth của iPhone.'),
                            TextButton(
                                onPressed: !device.ready
                                    ? null
                                    : () async {
                                        final confirm = await showDialog<bool>(
                                            context: context,
                                            builder: (dialog) => AlertDialog(
                                                  title: const Text(
                                                      'Xóa ghép nối Bluetooth?'),
                                                  content: const Text(
                                                      'Bạn sẽ cần ghép nối lại điện thoại.'),
                                                  actions: [
                                                    TextButton(
                                                        onPressed: () =>
                                                            Navigator.pop(
                                                                dialog, false),
                                                        child:
                                                            const Text('Hủy')),
                                                    FilledButton(
                                                        onPressed: () =>
                                                            Navigator.pop(
                                                                dialog, true),
                                                        child:
                                                            const Text('Xóa'))
                                                  ],
                                                ));
                                        if (confirm == true && context.mounted)
                                          await changeBle(clearBonds: true);
                                      },
                                child: const Text('Xóa ghép nối cũ')),
                          ]),
                    ],
                  ))),
        if (android || kIsWeb)
          Card(
              child: Padding(
                  padding: const EdgeInsets.all(16),
                  child: Column(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    children: [
                      const Text('Thông báo',
                          style: TextStyle(
                              fontSize: 18, fontWeight: FontWeight.w700)),
                      SwitchListTile(
                          contentPadding: EdgeInsets.zero,
                          title: const Text('Hiện thông báo'),
                          value: st.notifyEnabled,
                          onChanged: android ? ctrl.setNotifyEnabled : null),
                      if (st.notifyEnabled) ...[
                        SwitchListTile(
                            contentPadding: EdgeInsets.zero,
                            title: const Text('Ẩn mã OTP'),
                            value: st.hideOtp,
                            onChanged: ctrl.setHideOtp),
                        TextButton(
                            onPressed: ctrl.openAndroidNotificationAccess,
                            child: const Text('Cấp quyền thông báo')),
                        ExpansionTile(
                            tilePadding: EdgeInsets.zero,
                            title: const Text('Ứng dụng được phép'),
                            children: [
                              Wrap(
                                  spacing: 8,
                                  runSpacing: 4,
                                  children: apps.entries
                                      .map((entry) => FilterChip(
                                          label: Text(entry.value),
                                          selected: st.allowedApps
                                              .contains(entry.key),
                                          onSelected: (value) =>
                                              ctrl.toggleApp(entry.key, value)))
                                      .toList()),
                            ]),
                      ],
                    ],
                  ))),
        Card(
            child: Padding(
                padding: const EdgeInsets.all(16),
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    const Text('Nhạc',
                        style: TextStyle(
                            fontSize: 18, fontWeight: FontWeight.w700)),
                    if (!ios)
                      SwitchListTile(
                          contentPadding: EdgeInsets.zero,
                          title: const Text('Đồng bộ bài đang phát'),
                          value: st.mediaSyncEnabled,
                          onChanged: android ? ctrl.setMediaSyncEnabled : null),
                    if (ios)
                      ListTile(
                          contentPadding: EdgeInsets.zero,
                          leading: const Icon(CupertinoIcons.music_note),
                          title: const Text('Đồng bộ qua Bluetooth'),
                          trailing: Text(t['ble_ams_ready'] == true
                              ? 'Đã bật'
                              : 'Chưa sẵn sàng')),
                    if (st.lastMedia != null)
                      ListTile(
                          contentPadding: EdgeInsets.zero,
                          title: Text(st.lastMedia!.title),
                          subtitle: Text(st.lastMedia!.artist),
                          leading: const Icon(CupertinoIcons.music_note_2)),
                    if (device.ready && device.activeDeviceId != null)
                      LyricsPanel(
                          key: ValueKey(device.activeDeviceId),
                          deviceId: device.activeDeviceId!),
                  ],
                ))),
      ]),
    );
  }
}
