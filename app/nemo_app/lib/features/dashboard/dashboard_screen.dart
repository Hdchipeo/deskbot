import 'dart:math';

import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:go_router/go_router.dart';

import '../../core/media/deskbot_media.dart';
import '../../core/network/ws_client.dart';
import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';
import '../quick_start/quick_start_controller.dart';
import '../quick_start/quick_start_section.dart';
import '../scenarios/scenario_catalog.dart';
import 'standard_dashboard_screen.dart';

class DashboardScreen extends ConsumerWidget {
  const DashboardScreen({super.key});

  @override
  Widget build(BuildContext context, WidgetRef ref) {
    final active = ref.watch(
      deviceControllerProvider.select((state) => state.activeDevice),
    );
    final userId = ref.watch(
      authControllerProvider.select((auth) => auth.user?.id),
    );
    final epoch = active?.ownershipVersion;
    if (active == null ||
        !active.quickStartEnabled ||
        userId == null ||
        epoch == null) {
      return const StandardDashboardScreen();
    }
    final scope = (
      userId: userId,
      deviceId: active.deviceId,
      ownershipVersion: epoch,
    );
    final revoked = ref.watch(
      quickStartProvider(scope).select((value) => value.unavailable),
    );
    if (revoked) return const StandardDashboardScreen();
    return _QuickStartDashboard(key: ValueKey(scope), scope: scope);
  }
}

class _QuickStartDashboard extends ConsumerStatefulWidget {
  const _QuickStartDashboard({super.key, required this.scope});

  final QuickStartScope scope;

  @override
  ConsumerState<_QuickStartDashboard> createState() =>
      _QuickStartDashboardState();
}

class _QuickStartDashboardState extends ConsumerState<_QuickStartDashboard> {
  bool _busy = false;
  String? _lastScenario;
  int _runGeneration = 0;

  Future<void> _run(bool stop) async {
    if (_busy) return;
    final ctrl = ref.read(deviceControllerProvider.notifier);
    final scenariosCtrl = ref.read(scenariosControllerProvider.notifier);
    final id = ctrl.selectedId;
    final generation = ++_runGeneration;
    bool current() =>
        mounted && generation == _runGeneration && ctrl.selectedId == id;
    setState(() => _busy = true);
    try {
      if (stop) {
        final ok = await scenariosCtrl.stop();
        if (!ok) throw StateError('Stop failed');
        if (current()) setState(() => _lastScenario = null);
      } else {
        await scenariosCtrl.ensureLoaded();
        if (!current()) return;
        final available = ref
            .read(scenariosControllerProvider)
            .items
            .map((item) => (item['name'] ?? '').toString())
            .where((name) => name.isNotEmpty)
            .toSet()
            .toList();
        final choices = available
            .where((name) => name != _lastScenario)
            .toList();
        final options = choices.isEmpty ? available : choices;
        if (options.isEmpty) throw StateError('No scenarios');
        final name = options[Random().nextInt(options.length)];
        final ok = await scenariosCtrl.play(name);
        if (!ok) throw StateError('Play failed');
        if (current()) setState(() => _lastScenario = name);
      }
    } catch (_) {
      if (current()) {
        ScaffoldMessenger.of(context).showSnackBar(
          const SnackBar(content: Text('Chưa thực hiện được kịch bản')),
        );
      }
    } finally {
      if (current()) setState(() => _busy = false);
    }
  }

  @override
  Widget build(BuildContext context) {
    final device = ref.watch(deviceControllerProvider);
    ref.listen(
      deviceControllerProvider.select(
        (state) => (state.activeDeviceId, state.activeDevice?.ownershipVersion),
      ),
      (_, __) {
        setState(() {
          _runGeneration++;
          _busy = false;
          _lastScenario = null;
        });
      },
    );
    final t = device.telemetry;
    final active = device.activeDevice;
    final scope = widget.scope;
    final online = device.ready;
    final status = online
        ? 'Trực tuyến'
        : device.wsState == WsConnectionState.connecting
        ? 'Đang kết nối'
        : active == null
        ? 'Chưa kết nối'
        : 'Ngoại tuyến';
    final voice = switch (t['voice_state']) {
      'speaking' => 'Đang trò chuyện',
      'listening' => 'Đang lắng nghe',
      'connecting' => 'Đang mở hội thoại',
      'sleeping' => 'Đang ngủ',
      _ => null,
    };
    final battery = t['batt'] ?? t['battery_pct'];
    final theme = t['theme'] ?? t['eye_theme'];
    final currentScenario = t['scenario'];
    final scenario = !online
        ? null
        : currentScenario is String &&
              currentScenario.isNotEmpty &&
              !['idle', 'none'].contains(currentScenario)
        ? ScenarioCatalog.displayTitle(currentScenario)
        : _lastScenario == null
        ? null
        : 'Vừa chọn: ${ScenarioCatalog.displayTitle(_lastScenario!)}';
    return RefreshIndicator(
      onRefresh: () => active == null
          ? ref.read(deviceControllerProvider.notifier).loadDevices()
          : ref.read(deviceControllerProvider.notifier).refreshStatus(),
      child: ListView(
        padding: const EdgeInsets.all(16),
        physics: const AlwaysScrollableScrollPhysics(),
        children: [
          Card(
            clipBehavior: Clip.antiAlias,
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.stretch,
              children: [
                Padding(
                  padding: const EdgeInsets.all(16),
                  child: Column(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    children: [
                      Row(
                        children: [
                          ClipRRect(
                            borderRadius: BorderRadius.circular(12),
                            child: Image.asset(
                              DeskbotMedia.closeupPhoto,
                              width: 52,
                              height: 52,
                              fit: BoxFit.cover,
                            ),
                          ),
                          const SizedBox(width: 12),
                          Expanded(
                            child: Column(
                              crossAxisAlignment: CrossAxisAlignment.start,
                              children: [
                                Text(
                                  active?.name ?? 'Nemo',
                                  style: Theme.of(context).textTheme.titleLarge
                                      ?.copyWith(fontWeight: FontWeight.w700),
                                ),
                                const SizedBox(height: 8),
                                Wrap(
                                  spacing: 8,
                                  runSpacing: 8,
                                  crossAxisAlignment: WrapCrossAlignment.center,
                                  children: [
                                    _StatusBadge(label: status, online: online),
                                    if (online &&
                                        battery is num &&
                                        battery >= 0 &&
                                        battery <= 100)
                                      _RobotDetail(
                                        icon: Icons.battery_std_rounded,
                                        label: '${battery.toInt()}%',
                                        semanticsLabel:
                                            'Pin ${battery.toInt()}%',
                                      ),
                                  ],
                                ),
                              ],
                            ),
                          ),
                        ],
                      ),
                      if (online &&
                          (voice != null ||
                              t['sd_mounted'] is bool ||
                              NemoTheme.eyeThemeLabels.containsKey(theme) ||
                              t['ble_ios_connected'] == true)) ...[
                        const SizedBox(height: 12),
                        Wrap(
                          spacing: 12,
                          runSpacing: 8,
                          crossAxisAlignment: WrapCrossAlignment.center,
                          children: [
                            if (voice != null)
                              _RobotDetail(
                                icon: CupertinoIcons.waveform_path,
                                label: voice,
                              ),
                            if (t['sd_mounted'] is bool)
                              _RobotDetail(
                                icon: Icons.sd_card_outlined,
                                label: t['sd_mounted'] == true
                                    ? 'Có thẻ SD'
                                    : 'Chưa có thẻ SD',
                              ),
                            if (theme is String &&
                                NemoTheme.eyeThemeLabels.containsKey(theme))
                              _RobotDetail(
                                icon: Icons.visibility_outlined,
                                label: NemoTheme.eyeThemeLabels[theme]!,
                                semanticsLabel:
                                    'Kiểu mắt ${NemoTheme.eyeThemeLabels[theme]!}',
                              ),
                            if (t['ble_ios_connected'] == true)
                              const _RobotDetail(
                                icon: CupertinoIcons.bluetooth,
                                label: 'iPhone',
                              ),
                          ],
                        ),
                      ],
                      if (active == null) ...[
                        const SizedBox(height: 12),
                        SizedBox(
                          width: double.infinity,
                          child: FilledButton.icon(
                            onPressed: () => context.push('/pair'),
                            icon: const Icon(CupertinoIcons.qrcode_viewfinder),
                            label: const Text('Ghép nối Deskbot'),
                          ),
                        ),
                      ],
                    ],
                  ),
                ),
                if (active != null) ...[
                  const _SettingsDivider(),
                  ListTile(
                    minTileHeight: 56,
                    minLeadingWidth: 32,
                    horizontalTitleGap: 12,
                    enabled: online && !_busy,
                    onTap: online && !_busy ? () => _run(false) : null,
                    leading: const _SettingsGlyph(icon: CupertinoIcons.shuffle),
                    title: Text(_busy ? 'Đang gửi…' : 'Kịch bản ngẫu nhiên'),
                    subtitle: scenario == null ? null : Text(scenario),
                    trailing: IconButton.outlined(
                      constraints: const BoxConstraints(
                        minHeight: 48,
                        minWidth: 48,
                      ),
                      tooltip: 'Dừng kịch bản',
                      onPressed: online && !_busy ? () => _run(true) : null,
                      icon: const Icon(CupertinoIcons.stop_fill, size: 18),
                    ),
                  ),
                ],
              ],
            ),
          ),
          const SizedBox(height: 12),
          QuickStartSection(
            key: ValueKey(scope),
            scope: scope,
            hasDevices: device.devices.isNotEmpty,
          ),
          if (active != null) ...[
            const SizedBox(height: 12),
            Card(
              clipBehavior: Clip.antiAlias,
              child: Column(
                children: [
                  ListTile(
                    minTileHeight: 52,
                    minLeadingWidth: 32,
                    horizontalTitleGap: 12,
                    leading: const _SettingsGlyph(
                      icon: CupertinoIcons.music_note_2,
                    ),
                    title: const Text('Thông báo & nhạc'),
                    trailing: const Icon(CupertinoIcons.chevron_right),
                    onTap: () => context.push('/bridge'),
                  ),
                  const _SettingsDivider(),
                  ListTile(
                    minTileHeight: 52,
                    minLeadingWidth: 32,
                    horizontalTitleGap: 12,
                    leading: const _SettingsGlyph(
                      icon: CupertinoIcons.arrow_down_circle,
                    ),
                    title: const Text('Cập nhật firmware'),
                    trailing: const Icon(CupertinoIcons.chevron_right),
                    onTap: () => context.push(
                      '/ota/${Uri.encodeComponent(active.deviceId)}',
                    ),
                  ),
                ],
              ),
            ),
          ],
        ],
      ),
    );
  }
}

class _SettingsDivider extends StatelessWidget {
  const _SettingsDivider();

  @override
  Widget build(BuildContext context) => Divider(
    height: 1,
    indent: 16,
    endIndent: 16,
    color: Theme.of(context).dividerColor,
  );
}

class _SettingsGlyph extends StatelessWidget {
  const _SettingsGlyph({required this.icon});

  final IconData icon;

  @override
  Widget build(BuildContext context) {
    final colors = Theme.of(context).colorScheme;
    return Container(
      width: 32,
      height: 32,
      alignment: Alignment.center,
      decoration: BoxDecoration(
        color: colors.surfaceContainerHighest,
        borderRadius: BorderRadius.circular(8),
      ),
      child: Icon(icon, size: 18, color: colors.onSurfaceVariant),
    );
  }
}

class _StatusBadge extends StatelessWidget {
  const _StatusBadge({required this.label, required this.online});

  final String label;
  final bool online;

  @override
  Widget build(BuildContext context) {
    final colors = Theme.of(context).colorScheme;
    final foreground = online ? NemoTheme.good : colors.onSurfaceVariant;
    return DecoratedBox(
      decoration: BoxDecoration(
        color: online ? NemoTheme.goodSoft : colors.surfaceContainerHighest,
        borderRadius: BorderRadius.circular(16),
      ),
      child: Padding(
        padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 4),
        child: Row(
          mainAxisSize: MainAxisSize.min,
          children: [
            Icon(Icons.circle, size: 7, color: foreground),
            const SizedBox(width: 6),
            Flexible(
              child: Text(
                label,
                style: Theme.of(context).textTheme.labelMedium
                    ?.copyWith(color: foreground),
              ),
            ),
          ],
        ),
      ),
    );
  }
}

class _RobotDetail extends StatelessWidget {
  const _RobotDetail({
    required this.icon,
    required this.label,
    this.semanticsLabel,
  });

  final IconData icon;
  final String label;
  final String? semanticsLabel;

  @override
  Widget build(BuildContext context) {
    final color = Theme.of(context).colorScheme.onSurfaceVariant;
    return Row(
      mainAxisSize: MainAxisSize.min,
      children: [
        Icon(icon, size: 16, color: color),
        const SizedBox(width: 4),
        Flexible(
          child: Text(
            label,
            semanticsLabel: semanticsLabel,
            style: Theme.of(context).textTheme.bodySmall
                ?.copyWith(color: color),
          ),
        ),
      ],
    );
  }
}
