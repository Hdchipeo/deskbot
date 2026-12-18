import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:go_router/go_router.dart';

import '../../core/media/deskbot_media.dart';
import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';

class DashboardScreen extends ConsumerWidget {
  const DashboardScreen({super.key});

  @override
  Widget build(BuildContext context, WidgetRef ref) {
    final devState = ref.watch(deviceControllerProvider);
    final active = devState.activeDevice;
    final t = devState.telemetry;

    if (active == null) {
      return ListView(
        padding: const EdgeInsets.all(16),
        children: [
          DeskbotHeroBackdropCard(
            imagePath: DeskbotMedia.heroPhoto,
            padding: const EdgeInsets.all(22),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text(
                  'DESKBOT NEMO',
                  style: NemoTheme.eyebrowStyle(
                      dark: true, color: NemoTheme.accentHover),
                ),
                const SizedBox(height: 10),
                const Text(
                  'Kết nối Deskbot-2 của bạn',
                  style: TextStyle(
                    color: Colors.white,
                    fontSize: 22,
                    fontWeight: FontWeight.w800,
                    height: 1.2,
                  ),
                ),
                const SizedBox(height: 8),
                const Text(
                  'Quét mã QR hoặc nhập mã 6 ký tự hiển thị trên màn hình Deskbot để bắt đầu điều khiển từ điện thoại.',
                  style: TextStyle(
                      color: Color(0xFFE4E4E7), fontSize: 13, height: 1.45),
                ),
                const SizedBox(height: 18),
                FilledButton.icon(
                  onPressed: () => context.push('/pair'),
                  icon: const Icon(CupertinoIcons.qrcode_viewfinder, size: 19),
                  label: const Text('Ghép nối Deskbot ngay'),
                ),
              ],
            ),
          ),
          const SizedBox(height: 12),
          Card(
            child: ListTile(
              contentPadding:
                  const EdgeInsets.symmetric(horizontal: 18, vertical: 8),
              leading: const CircleAvatar(
                backgroundColor: NemoTheme.accentSoft,
                child: Icon(CupertinoIcons.bell_fill,
                    color: NemoTheme.accentDeep, size: 20),
              ),
              title: const Text(
                'Thử Thông báo & Trình phát nhạc',
                style: TextStyle(fontWeight: FontWeight.w700, fontSize: 14),
              ),
              subtitle: const Text(
                'Cài đặt đẩy thông báo Zalo, Messenger, Facebook và đồng bộ nhạc',
                style: TextStyle(color: NemoTheme.inkMuted, fontSize: 12),
              ),
              trailing: const Icon(CupertinoIcons.chevron_right,
                  size: 17, color: NemoTheme.inkMuted),
              onTap: () => context.push('/bridge'),
            ),
          ),
          const SizedBox(height: 14),
          const DeskbotPhotoGalleryStrip(eyebrow: 'KHÁM PHÁ DESKBOT-2'),
        ],
      );
    }

    final isOnline = devState.ready;
    final wifiRssi = t['wifi_rssi'] ?? active.wifiRssi;
    final batNum = (t['battery_pct'] ?? active.batteryPct) as num?;
    final batPct = batNum?.toInt();
    final eyeTheme = t['eye_theme'] ?? active.eyeTheme;
    final scenario = (t['scenario'] ?? '').toString().trim();
    final playing =
        isOnline && !['', 'idle', 'none', 'Đang nghỉ ngơi'].contains(scenario);

    return RefreshIndicator(
      color: NemoTheme.accent,
      onRefresh: () =>
          ref.read(deviceControllerProvider.notifier).refreshStatus(),
      child: ListView(
        padding: const EdgeInsets.all(16),
        children: [
          DeskbotHeroBackdropCard(
            imagePath: DeskbotMedia.companionPhoto,
            padding: const EdgeInsets.all(20),
            child:
                Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
              Row(children: [
                Icon(Icons.circle,
                    size: 10,
                    color: isOnline ? Colors.greenAccent : Colors.white60),
                const SizedBox(width: 8),
                Expanded(
                    child: Text(isOnline ? 'Trực tuyến' : 'Ngoại tuyến',
                        style: const TextStyle(color: Colors.white))),
                IconButton(
                    tooltip: 'Làm mới',
                    color: Colors.white,
                    icon: const Icon(CupertinoIcons.refresh),
                    onPressed: () => ref
                        .read(deviceControllerProvider.notifier)
                        .refreshStatus()),
              ]),
              const SizedBox(height: 24),
              Text(active.name,
                  maxLines: 1,
                  overflow: TextOverflow.ellipsis,
                  style: const TextStyle(
                      color: Colors.white,
                      fontSize: 28,
                      fontWeight: FontWeight.bold)),
              const SizedBox(height: 16),
              FilledButton.icon(
                  onPressed: () => context.push('/bridge'),
                  icon: const Icon(CupertinoIcons.music_note_2),
                  label: const Text('Nhạc và thông báo')),
            ]),
          ),
          const SizedBox(height: 14),
          if (playing)
            Card(
                child: ListTile(
                    title: Text(scenario,
                        maxLines: 2, overflow: TextOverflow.ellipsis),
                    trailing: IconButton(
                        tooltip: 'Dừng',
                        icon: const Icon(Icons.stop_circle),
                        onPressed: () => ref
                            .read(deviceControllerProvider.notifier)
                            .sendRpc('stop_scenario')))),
          if (isOnline)
            Card(
                child: Column(children: [
              if (batPct != null)
                ListTile(
                    leading: const Icon(Icons.battery_std),
                    title: const Text('Pin'),
                    trailing: Text('$batPct%')),
              if (wifiRssi is num)
                ListTile(
                    leading: const Icon(Icons.wifi),
                    title: const Text('Wi-Fi'),
                    trailing: Text(wifiRssi >= -60
                        ? 'Tốt'
                        : wifiRssi >= -75
                            ? 'Ổn định'
                            : 'Yếu')),
              if (t['sd_mounted'] is bool)
                ListTile(
                    leading: const Icon(Icons.sd_card_outlined),
                    title: const Text('Thẻ nhớ'),
                    trailing:
                        Text(t['sd_mounted'] == true ? 'Đã gắn' : 'Chưa gắn')),
              if (eyeTheme != null &&
                  NemoTheme.eyeThemeLabels.containsKey(eyeTheme))
                ListTile(
                    leading: const Icon(Icons.visibility_outlined),
                    title: const Text('Mắt'),
                    trailing: Text(NemoTheme.eyeThemeLabels[eyeTheme]!)),
            ])),
        ],
      ),
    );
  }
}
