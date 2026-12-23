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
  int _selectedIndex = 0;
  bool _visitedScenarios = false;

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
    final auth = ref.watch(authControllerProvider);
    final devState = ref.watch(deviceControllerProvider);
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
      backgroundColor: NemoTheme.surfaceSoft,
      appBar: AppBar(
        centerTitle: false,
        title: const Text('Nemo',
            maxLines: 1,
            overflow: TextOverflow.ellipsis,
            style: TextStyle(fontWeight: FontWeight.w800)),
        actions: [
          if (devState.devices.isNotEmpty)
            PopupMenuButton<String>(
              tooltip: 'Chọn Deskbot',
              icon: const Icon(CupertinoIcons.device_phone_portrait, size: 21),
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
            onPressed: devState.activeDevice == null
                ? null
                : () => context.push('/bridge'),
            icon: const Icon(CupertinoIcons.bell, size: 21),
          ),
          IconButton(
            tooltip: 'Cập nhật firmware',
            onPressed: devState.activeDeviceId == null
                ? null
                : () => context.push(
                    '/ota/${Uri.encodeComponent(devState.activeDeviceId!)}'),
            icon: const Icon(Icons.system_update_alt, size: 21),
          ),
          IconButton(
            tooltip: 'Ghép nối Deskbot',
            onPressed: () => context.push('/pair'),
            icon: const Icon(CupertinoIcons.qrcode_viewfinder, size: 21),
          ),
          PopupMenuButton<String>(
            tooltip: 'Tài khoản và quyền riêng tư',
            onSelected: (action) {
              if (action == 'devices') {
                context.push('/devices');
              } else if (action == 'logout') {
                ref.read(authControllerProvider.notifier).logout().then((_) {
                  if (context.mounted) context.go('/login');
                });
              } else if (action == 'privacy') {
                openPrivacy(context);
              } else {
                showDialog<void>(
                    context: context,
                    barrierDismissible: false,
                    builder: (_) => const DeleteNemo());
              }
            },
            itemBuilder: (_) => const [
              PopupMenuItem(value: 'devices', child: Text('Quản lý thiết bị')),
              PopupMenuItem(
                  value: 'privacy', child: Text('Chính sách quyền riêng tư')),
              PopupMenuItem(value: 'logout', child: Text('Đăng xuất')),
              PopupMenuItem(value: 'delete', child: Text('Xóa tài khoản Nemo')),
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
              key: ValueKey((auth.user?.id, devState.activeDeviceId)),
              index: _selectedIndex == 1 ? 1 : 0,
              children: [
                _selectedIndex == 1
                    ? const SizedBox.shrink()
                    : KeyedSubtree(
                        key: ValueKey((
                          _selectedIndex,
                          _selectedIndex == 2 && devState.ready
                        )),
                        child: pages[_selectedIndex]),
                if (_visitedScenarios)
                  TickerMode(
                      enabled: _selectedIndex == 1,
                      child: KeyedSubtree(
                          key: ValueKey(devState.ready), child: pages[1])),
              ],
            ),
      bottomNavigationBar: _AppleStyleTabBar(
        tabs: _tabs,
        selectedIndex: _selectedIndex,
        onSelected: (idx) => setState(() {
          _selectedIndex = idx;
          if (idx == 1) _visitedScenarios = true;
        }),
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
    return Container(
      decoration: const BoxDecoration(
        color: Color(0xF8FFFFFF),
        border: Border(top: BorderSide(color: NemoTheme.border, width: 0.7)),
      ),
      child: SafeArea(
        top: false,
        child: SizedBox(
          height: 58,
          child: Row(
            children: List.generate(tabs.length, (idx) {
              final tab = tabs[idx];
              final selected = idx == selectedIndex;
              final color =
                  selected ? NemoTheme.accent : const Color(0xFF8E8E93);
              return Expanded(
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
                        color: color,
                      ),
                      const SizedBox(height: 3),
                      Text(
                        tab.label,
                        maxLines: 1,
                        overflow: TextOverflow.ellipsis,
                        style: TextStyle(
                          fontSize: 10.0,
                          fontWeight:
                              selected ? FontWeight.w600 : FontWeight.w500,
                          letterSpacing: -0.1,
                          color: color,
                        ),
                      ),
                    ],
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
