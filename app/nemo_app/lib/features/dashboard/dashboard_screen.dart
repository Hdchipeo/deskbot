import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:go_router/go_router.dart';

import '../../core/media/deskbot_media.dart';
import '../../core/network/ws_client.dart';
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
                  'YOUR DESKTOP COMPANION',
                  style: NemoTheme.eyebrowStyle(dark: true, color: NemoTheme.accentHover),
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
                  'Quét mã QR hoặc nhập mã 6 ký tự trên màn hình AMOLED để điều khiển biểu cảm, thông báo đẩy và lịch trình.',
                  style: TextStyle(color: Color(0xFFE4E4E7), fontSize: 13, height: 1.45),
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
              contentPadding: const EdgeInsets.symmetric(horizontal: 18, vertical: 8),
              leading: const CircleAvatar(
                backgroundColor: NemoTheme.accentSoft,
                child: Icon(CupertinoIcons.bell_fill, color: NemoTheme.accentDeep, size: 20),
              ),
              title: const Text(
                'Thử Thông báo & Trình phát nhạc',
                style: TextStyle(fontWeight: FontWeight.w700, fontSize: 14),
              ),
              subtitle: const Text(
                'Xem cấu hình đẩy thông báo Zalo/FB/Messenger & đồng bộ Spotify',
                style: TextStyle(color: NemoTheme.inkMuted, fontSize: 12),
              ),
              trailing: const Icon(CupertinoIcons.chevron_right, size: 17, color: NemoTheme.inkMuted),
              onTap: () => context.push('/bridge'),
            ),
          ),
          const SizedBox(height: 14),
          const DeskbotPhotoGalleryStrip(eyebrow: 'KHÁM PHÁ DESKBOT-2'),
        ],
      );
    }

    final isOnline = active.online || t.isNotEmpty;
    final wifiRssi = t['wifi_rssi'] ?? active.wifiRssi;
    final batNum = (t['battery_pct'] ?? active.batteryPct) as num?;
    final batPct = batNum?.toInt();
    final sdOk = t['sd_mounted'] == true ? 'Sẵn sàng' : 'Chưa gắn thẻ';
    final eyeTheme = (t['eye_theme'] ?? active.eyeTheme ?? 'emo_classic').toString();
    final activeScenario = (t['scenario'] ?? 'Đang nghỉ (Idle)').toString();
    final wsConnected = devState.wsState == WsConnectionState.connected;

    final Color batColor = batPct == null
        ? NemoTheme.inkMuted
        : (batPct >= 50 ? NemoTheme.good : (batPct >= 20 ? const Color(0xFFA16207) : NemoTheme.danger));

    return RefreshIndicator(
      color: NemoTheme.accent,
      onRefresh: () => ref.read(deviceControllerProvider.notifier).refreshStatus(),
      child: ListView(
        padding: const EdgeInsets.all(16),
        children: [
          if (!isOnline) ...[
            Container(
              padding: const EdgeInsets.symmetric(horizontal: 14, vertical: 12),
              decoration: BoxDecoration(
                color: NemoTheme.warnBg,
                borderRadius: BorderRadius.circular(16),
                border: Border.all(color: NemoTheme.warnBorder),
              ),
              child: Row(
                children: [
                  const Icon(CupertinoIcons.wifi_exclamationmark, color: NemoTheme.warnInk, size: 20),
                  const SizedBox(width: 10),
                  const Expanded(
                    child: Text(
                      'Mất kết nối cloud — kiểm tra nguồn điện & Wi-Fi của Deskbot.',
                      style: TextStyle(
                        color: NemoTheme.warnInk,
                        fontSize: 12.5,
                        fontWeight: FontWeight.w600,
                      ),
                    ),
                  ),
                  TextButton(
                    onPressed: () => context.push('/pair'),
                    child: const Text('Kết nối', style: TextStyle(color: NemoTheme.warnInk)),
                  ),
                ],
              ),
            ),
            const SizedBox(height: 12),
          ],
          DeskbotHeroBackdropCard(
            imagePath: DeskbotMedia.companionPhoto,
            padding: const EdgeInsets.all(20),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Row(
                  children: [
                    Text(
                      'YOUR DESKTOP COMPANION',
                      style: NemoTheme.eyebrowStyle(dark: true, color: NemoTheme.accentHover),
                    ),
                    const Spacer(),
                    Container(
                      padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 4),
                      decoration: BoxDecoration(
                        color: isOnline ? const Color(0x28148449) : const Color(0x28C1272D),
                        borderRadius: BorderRadius.circular(999),
                        border: Border.all(
                          color: isOnline ? const Color(0xFF22C55E) : const Color(0xFFF87171),
                        ),
                      ),
                      child: Row(
                        mainAxisSize: MainAxisSize.min,
                        children: [
                          Container(
                            width: 7,
                            height: 7,
                            decoration: BoxDecoration(
                              shape: BoxShape.circle,
                              color: isOnline ? const Color(0xFF4ADE80) : const Color(0xFFFCA5A5),
                            ),
                          ),
                          const SizedBox(width: 6),
                          Text(
                            isOnline ? 'Trực tuyến' : 'Ngoại tuyến',
                            style: const TextStyle(
                              color: Colors.white,
                              fontSize: 11,
                              fontWeight: FontWeight.w600,
                            ),
                          ),
                        ],
                      ),
                    ),
                  ],
                ),
                const SizedBox(height: 10),
                Text(
                  active.name,
                  style: const TextStyle(
                    color: Colors.white,
                    fontSize: 22,
                    fontWeight: FontWeight.w800,
                  ),
                ),
                const SizedBox(height: 4),
                Text(
                  'ID: ${active.deviceId} · WS: ${devState.wsState.name}',
                  style: NemoTheme.monoStyle(size: 11.5, color: const Color(0xFFA1A1AA)),
                ),
                const SizedBox(height: 16),
                Row(
                  children: [
                    Expanded(
                      child: OutlinedButton.icon(
                        style: studioDarkCardButtonStyle(primary: true),
                        onPressed: () => context.push('/bridge'),
                        icon: const Icon(CupertinoIcons.bell, size: 17),
                        label: const Text('Thông báo & Nhạc'),
                      ),
                    ),
                    const SizedBox(width: 10),
                    OutlinedButton.icon(
                      style: studioDarkCardButtonStyle(),
                      onPressed: () => ref.read(deviceControllerProvider.notifier).refreshStatus(),
                      icon: const Icon(CupertinoIcons.arrow_clockwise, size: 17),
                      label: const Text('Làm mới'),
                    ),
                  ],
                ),
              ],
            ),
          ),
          const SizedBox(height: 12),
          GridView.count(
            crossAxisCount: 2,
            shrinkWrap: true,
            physics: const NeverScrollableScrollPhysics(),
            mainAxisSpacing: 10,
            crossAxisSpacing: 10,
            childAspectRatio: 1.48,
            children: [
              _StudioMetricCard(
                eyebrow: '01 / NĂNG LƯỢNG',
                value: batPct != null ? '$batPct%' : '--',
                footer: ClipRRect(
                  borderRadius: BorderRadius.circular(999),
                  child: LinearProgressIndicator(
                    value: batPct != null ? (batPct.clamp(0, 100) / 100.0) : 0.0,
                    minHeight: 5,
                    backgroundColor: const Color(0xFFE5E7EB),
                    valueColor: AlwaysStoppedAnimation<Color>(batColor),
                  ),
                ),
              ),
              _StudioMetricCard(
                eyebrow: '02 / TÍN HIỆU WI-FI',
                value: wifiRssi != null ? '$wifiRssi dBm' : '--',
                sub: wifiRssi != null ? 'Kết nối ổn định' : 'Chờ đồng bộ',
              ),
              _StudioMetricCard(
                eyebrow: '03 / THẺ NHỚ SD',
                value: sdOk,
                sub: t['free_heap_kb'] != null ? 'RAM trống: ${t['free_heap_kb']} KB' : 'microSD 1-bit',
              ),
              _StudioMetricCard(
                eyebrow: '04 / GIAO DIỆN MẮT',
                value: NemoTheme.eyeThemeLabels[eyeTheme] ?? eyeTheme,
                sub: eyeTheme,
                trailingDotColor: NemoTheme.colorForEyeTheme(eyeTheme),
              ),
            ],
          ),
          const SizedBox(height: 12),
          Container(
            padding: const EdgeInsets.all(18),
            decoration: BoxDecoration(
              color: NemoTheme.surfaceSoft,
              borderRadius: BorderRadius.circular(24),
              border: Border.all(color: NemoTheme.border),
            ),
            child: Row(
              children: [
                Expanded(
                  child: Column(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    children: [
                      Text('HOẠT ĐỘNG HIỆN TẠI', style: NemoTheme.eyebrowStyle()),
                      const SizedBox(height: 6),
                      Text(
                        activeScenario,
                        maxLines: 1,
                        overflow: TextOverflow.ellipsis,
                        style: const TextStyle(
                          fontWeight: FontWeight.w700,
                          fontSize: 16,
                          color: NemoTheme.ink,
                        ),
                      ),
                    ],
                  ),
                ),
                const SizedBox(width: 12),
                FilledButton(
                  onPressed: wsConnected
                      ? () => ref
                          .read(deviceControllerProvider.notifier)
                          .sendRpc('stop_scenario')
                      : null,
                  child: const Text('Dừng kịch bản'),
                ),
              ],
            ),
          ),
          const SizedBox(height: 14),
          const DeskbotPhotoGalleryStrip(),
        ],
      ),
    );
  }
}

class _StudioMetricCard extends StatelessWidget {
  const _StudioMetricCard({
    required this.eyebrow,
    required this.value,
    this.sub,
    this.footer,
    this.trailingDotColor,
  });

  final String eyebrow;
  final String value;
  final String? sub;
  final Widget? footer;
  final Color? trailingDotColor;

  @override
  Widget build(BuildContext context) {
    return Card(
      child: Padding(
        padding: const EdgeInsets.all(14),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          mainAxisAlignment: MainAxisAlignment.spaceBetween,
          children: [
            Row(
              children: [
                Expanded(
                  child: Text(
                    eyebrow,
                    maxLines: 1,
                    overflow: TextOverflow.ellipsis,
                    style: NemoTheme.eyebrowStyle(),
                  ),
                ),
                if (trailingDotColor != null)
                  Container(
                    width: 10,
                    height: 10,
                    decoration: BoxDecoration(
                      color: trailingDotColor,
                      shape: BoxShape.circle,
                      boxShadow: [
                        BoxShadow(color: trailingDotColor!.withValues(alpha: 0.45), blurRadius: 6),
                      ],
                    ),
                  ),
              ],
            ),
            Text(
              value,
              maxLines: 1,
              overflow: TextOverflow.ellipsis,
              style: const TextStyle(
                fontWeight: FontWeight.w800,
                fontSize: 17,
                color: NemoTheme.ink,
                letterSpacing: -0.3,
              ),
            ),
            if (footer != null)
              footer!
            else if (sub != null)
              Text(
                sub!,
                maxLines: 1,
                overflow: TextOverflow.ellipsis,
                style: const TextStyle(fontSize: 11.5, color: NemoTheme.inkMuted),
              ),
          ],
        ),
      ),
    );
  }
}
