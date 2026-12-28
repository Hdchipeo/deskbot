import '../auth/privacy.dart';
import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:go_router/go_router.dart';

import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';
import '../customize/customize_screen.dart';
import '../dashboard/dashboard_screen.dart';
import '../memory_mcp/memory_screen.dart';
import '../scenarios/scenarios_screen.dart';
import '../scheduler/schedule_screen.dart';
import '../voice_chat/voice_chat_screen.dart';

class NemoShellScreen extends ConsumerStatefulWidget {
  const NemoShellScreen({super.key});

  @override
  ConsumerState<NemoShellScreen> createState() => _NemoShellScreenState();
}

class _NemoShellScreenState extends ConsumerState<NemoShellScreen> {
  Set<int> _visitedTabs = {0};
  Object? _scopeKey;

  static const List<_AppleTabItem> _tabs = [
    _AppleTabItem(
      label: 'Tổng quan',
      icon: CupertinoIcons.square_grid_2x2,
      activeIcon: CupertinoIcons.square_grid_2x2_fill,
    ),
    _AppleTabItem(
      label: 'Kịch bản',
      icon: CupertinoIcons.play_rectangle,
      activeIcon: CupertinoIcons.play_rectangle_fill,
    ),
    _AppleTabItem(
      label: 'Tùy chỉnh',
      icon: CupertinoIcons.slider_horizontal_3,
      activeIcon: CupertinoIcons.slider_horizontal_3,
    ),
    _AppleTabItem(
      label: 'Lịch trình',
      icon: CupertinoIcons.alarm,
      activeIcon: CupertinoIcons.alarm_fill,
    ),
    _AppleTabItem(
      label: 'Ghi nhớ',
      icon: CupertinoIcons.lightbulb,
      activeIcon: CupertinoIcons.lightbulb_fill,
    ),
    _AppleTabItem(
      label: 'Hội thoại',
      icon: CupertinoIcons.chat_bubble_2,
      activeIcon: CupertinoIcons.chat_bubble_2_fill,
    ),
  ];

  @override
  Widget build(BuildContext context) {
    final c = context.nemoColors;
    final auth = ref.watch(authControllerProvider);
    final devState = ref.watch(deviceControllerProvider);
    final selectedIndex = ref.watch(shellTabIndexProvider);
    final nextScope = (auth.user?.id, devState.activeDeviceId);
    if (_scopeKey != nextScope) {
      _scopeKey = nextScope;
      _visitedTabs = {selectedIndex};
    } else if (!_visitedTabs.contains(selectedIndex)) {
      _visitedTabs = {..._visitedTabs, selectedIndex};
    }
    if (devState.activeDeviceId != null) {
      // Keep native phone forwarding active while other tabs are visible.
      ref.watch(phoneBridgeControllerProvider.notifier);
      ref.listen(
          deviceControllerProvider.select((value) => (
                value.ready,
                value.activeDeviceId,
                value.telemetry['calendar_protocol']
              )), (previous, next) {
        if (next.$1 && next.$3 == 1 && previous != next) {
          ref.read(scheduleControllerProvider.notifier).syncDatedCalendar();
        }
      });
    }

    const pages = [
      DashboardScreen(),
      ScenariosScreen(),
      CustomizeScreen(),
      ScheduleScreen(),
      MemoryScreen(),
      VoiceChatScreen(),
    ];

    return Scaffold(
      backgroundColor: c.canvas,
      appBar: AppBar(
        centerTitle: false,
        title: const Text('Nemo',
            maxLines: 1,
            overflow: TextOverflow.ellipsis),
        actions: [
          if (devState.devices.isNotEmpty)
            PopupMenuButton<String>(
              tooltip: 'Chọn Deskbot',
              icon: const Icon(CupertinoIcons.device_phone_portrait, size: 22),
              onSelected: (id) {
                if (id == 'manage_devices') {
                  context.push('/devices');
                } else {
                  ref.read(deviceControllerProvider.notifier).selectDevice(id);
                }
              },
              itemBuilder: (_) => [
                ...devState.devices.map((d) => PopupMenuItem<String>(
                      value: d.deviceId,
                      child: Text('${d.name} (${d.deviceId})'),
                    )),
                const PopupMenuDivider(),
                const PopupMenuItem(
                    value: 'manage_devices', child: Text('Quản lý thiết bị')),
              ],
            ),
          IconButton(
            tooltip: 'Thông báo & Trình phát nhạc',
            constraints: const BoxConstraints(minWidth: 48, minHeight: 48),
            onPressed: devState.activeDevice == null
                ? null
                : () => context.push('/bridge'),
            icon: const Icon(CupertinoIcons.bell, size: 22),
          ),
          PopupMenuButton<String>(
            tooltip: 'Tài khoản và tùy chọn thiết bị',
            icon: const Icon(Icons.more_horiz_rounded, size: 24),
            onSelected: (action) {
              if (action == 'bridge' && devState.activeDevice != null) {
                context.push('/bridge');
              } else if (action == 'ota' && devState.activeDeviceId != null) {
                context.push(
                    '/ota/${Uri.encodeComponent(devState.activeDeviceId!)}');
              } else if (action == 'pair') {
                context.push('/pair');
              } else if (action == 'devices') {
                context.push('/devices');
              } else if (action == 'logout') {
                ref.read(authControllerProvider.notifier).logout().then((_) {
                  if (context.mounted) context.go('/login');
                });
              } else if (action == 'privacy') {
                openPrivacy(context);
              } else if (action == 'delete') {
                showDialog<void>(
                    context: context,
                    barrierDismissible: false,
                    builder: (_) => const DeleteNemo());
              }
            },
            itemBuilder: (_) => [
              PopupMenuItem(
                value: 'bridge',
                enabled: devState.activeDevice != null,
                child: const Row(children: [
                  Icon(CupertinoIcons.music_note_2, size: 19),
                  SizedBox(width: 12),
                  Flexible(
                    child: Text('Thông báo & nhạc',
                        overflow: TextOverflow.ellipsis),
                  ),
                ]),
              ),
              PopupMenuItem(
                value: 'ota',
                enabled: devState.activeDeviceId != null,
                child: const Row(children: [
                  Icon(CupertinoIcons.arrow_down_circle, size: 19),
                  SizedBox(width: 12),
                  Flexible(
                    child: Text('Cập nhật firmware',
                        overflow: TextOverflow.ellipsis),
                  ),
                ]),
              ),
              const PopupMenuItem(
                value: 'pair',
                child: Row(children: [
                  Icon(CupertinoIcons.qrcode_viewfinder, size: 19),
                  SizedBox(width: 12),
                  Flexible(
                    child: Text('Ghép nối Deskbot',
                        overflow: TextOverflow.ellipsis),
                  ),
                ]),
              ),
              const PopupMenuItem(
                value: 'devices',
                child: Row(children: [
                  Icon(CupertinoIcons.device_phone_portrait, size: 19),
                  SizedBox(width: 12),
                  Flexible(
                    child: Text('Quản lý thiết bị',
                        overflow: TextOverflow.ellipsis),
                  ),
                ]),
              ),
              const PopupMenuDivider(),
              const PopupMenuItem(
                  value: 'privacy', child: Text('Chính sách quyền riêng tư')),
              const PopupMenuItem(value: 'logout', child: Text('Đăng xuất')),
              const PopupMenuItem(value: 'delete', child: Text('Xóa tài khoản Nemo')),
            ],
          ),
        ],
      ),
      body: devState.activeDevice == null && devState.devices.isNotEmpty
          ? ListView(children: [
              for (final device in devState.devices)
                ListTile(
                    title: Text(device.name),
                    subtitle: Text(device.deviceId),
                    onTap: () => ref
                        .read(deviceControllerProvider.notifier)
                        .selectDevice(device.deviceId)),
            ])
          : IndexedStack(
              key: ValueKey(nextScope),
              index: selectedIndex,
              children: List.generate(
                pages.length,
                (i) => _visitedTabs.contains(i)
                    ? TickerMode(
                        enabled: selectedIndex == i,
                        child: pages[i],
                      )
                    : const SizedBox.shrink(),
              ),
            ),
      bottomNavigationBar: _AppleStyleTabBar(
        tabs: _tabs,
        selectedIndex: selectedIndex,
        onSelected: (idx) {
          ref.read(shellTabIndexProvider.notifier).state = idx;
          setState(() => _visitedTabs = {..._visitedTabs, idx});
        },
      ),
    );
  }
}

class _AppleTabItem {
  const _AppleTabItem({
    required this.label,
    required this.icon,
    required this.activeIcon,
  });

  final String label;
  final IconData icon;
  final IconData activeIcon;
}

class _AppleStyleTabBar extends StatelessWidget {
  const _AppleStyleTabBar({
    required this.tabs,
    required this.selectedIndex,
    required this.onSelected,
  });

  final List<_AppleTabItem> tabs;
  final int selectedIndex;
  final ValueChanged<int> onSelected;

  @override
  Widget build(BuildContext context) {
    final c = context.nemoColors;
    const labelSize = 10.5;
    final scaledLabel = MediaQuery.textScalerOf(context).scale(labelSize);
    return DecoratedBox(
      decoration: BoxDecoration(
        color: c.surface,
        border: Border(top: BorderSide(color: c.border, width: 0.75)),
      ),
      child: SafeArea(
        top: false,
        child: SizedBox(
          height: 60 + (scaledLabel - labelSize).clamp(0.0, double.infinity) * 3,
          child: Row(
            children: List.generate(tabs.length, (idx) {
              final tab = tabs[idx];
              final selected = idx == selectedIndex;
              final color = selected ? c.accentText : c.textSecondary;
              return Expanded(
                child: Semantics(
                  button: true,
                  selected: selected,
                  label: tab.label,
                  onTap: () => onSelected(idx),
                  excludeSemantics: true,
                  child: InkWell(
                    onTap: () => onSelected(idx),
                    splashColor: Colors.transparent,
                    highlightColor: Colors.transparent,
                    child: Column(
                      mainAxisAlignment: MainAxisAlignment.center,
                      children: [
                        Icon(
                          selected ? tab.activeIcon : tab.icon,
                          size: 22,
                          color: selected ? c.accent : c.textSecondary,
                        ),
                        const SizedBox(height: 3),
                        Text(
                          tab.label,
                          textAlign: TextAlign.center,
                          maxLines: 2,
                          overflow: TextOverflow.ellipsis,
                          style: TextStyle(
                            fontSize: labelSize,
                            fontWeight:
                                selected ? FontWeight.w600 : FontWeight.w500,
                            letterSpacing: -0.1,
                            color: color,
                          ),
                        ),
                      ],
                    ),
                  ),
                ),
              );
            }),
          ),
        ),
      ),
    );
  }
}
