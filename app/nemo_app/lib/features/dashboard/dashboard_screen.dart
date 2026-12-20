import 'dart:async';
import 'dart:math';

import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:go_router/go_router.dart';

import '../../core/media/deskbot_media.dart';
import '../../core/network/ws_client.dart';
import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';
import '../scenarios/scenario_catalog.dart';

class DashboardScreen extends ConsumerStatefulWidget {
  const DashboardScreen({super.key});
  @override
  ConsumerState<DashboardScreen> createState() => _DashboardScreenState();
}

class _DashboardScreenState extends ConsumerState<DashboardScreen> {
  final _pages = PageController();
  Timer? _slideTimer;
  int _photo = 0;
  bool _busy = false;
  String? _lastScenario;
  List<String> _scenarios = [];

  @override
  void initState() {
    super.initState();
    _slideTimer = Timer.periodic(const Duration(seconds: 6), (_) {
      if (mounted &&
          _pages.hasClients &&
          !MediaQuery.of(context).disableAnimations) {
        _pages.animateToPage((_photo + 1) % DeskbotMedia.gallery.length,
            duration: const Duration(milliseconds: 500),
            curve: Curves.easeInOut);
      }
    });
  }

  @override
  void dispose() {
    _slideTimer?.cancel();
    _pages.dispose();
    super.dispose();
  }

  Future<void> _run(bool stop) async {
    if (_busy) return;
    final ctrl = ref.read(deviceControllerProvider.notifier);
    final id = ctrl.selectedId;
    setState(() => _busy = true);
    try {
      if (stop) {
        final reply = await ctrl.sendRpc('stop_scenario');
        if (reply['ok'] != true) throw StateError('Stop failed');
        if (mounted) setState(() => _lastScenario = null);
      } else {
        if (_scenarios.isEmpty) {
          final reply =
              await ctrl.sendRpc('list_scenarios', params: {'category': 'all'});
          if (reply['ok'] != true) throw StateError('List failed');
          final data = reply['data'];
          final raw = data is Map
              ? (data['sd_families'] ?? data['scenarios'] ?? data['items'])
              : data;
          if (raw is List) {
            _scenarios = raw
                .map((item) => item is Map
                    ? (item['name'] ?? item['family'] ?? '').toString()
                    : item.toString())
                .where((name) => name.isNotEmpty)
                .toSet()
                .toList();
          }
        }
        if (!mounted || ctrl.selectedId != id) return;
        final choices =
            _scenarios.where((name) => name != _lastScenario).toList();
        final options = choices.isEmpty ? _scenarios : choices;
        if (options.isEmpty) throw StateError('No scenarios');
        final name = options[Random().nextInt(options.length)];
        final reply =
            await ctrl.sendRpc('play_scenario', params: {'name': name});
        if (reply['ok'] != true) throw StateError('Play failed');
        if (mounted) setState(() => _lastScenario = name);
      }
    } catch (_) {
      if (mounted)
        ScaffoldMessenger.of(context).showSnackBar(
            const SnackBar(content: Text('Chưa thực hiện được kịch bản')));
    } finally {
      if (mounted) setState(() => _busy = false);
    }
  }

  @override
  Widget build(BuildContext context) {
    final device = ref.watch(deviceControllerProvider);
    final t = device.telemetry;
    final active = device.activeDevice;
    final online = device.ready;
    final status = online
        ? 'Trực tuyến'
        : device.wsState == WsConnectionState.connecting
            ? 'Đang kết nối'
            : 'Chưa kết nối';
    final voice = switch (t['voice_state']) {
      'speaking' => 'Đang trò chuyện',
      'listening' => 'Đang lắng nghe',
      'connecting' => 'Đang kết nối hội thoại',
      'idle' => 'Sẵn sàng',
      'sleeping' => 'Đang ngủ',
      _ => online ? 'Sẵn sàng' : 'Chờ kết nối',
    };
    final battery = t['batt'] ?? t['battery_pct'];
    final theme = t['theme'] ?? t['eye_theme'];
    final currentScenario = t['scenario'];
    return RefreshIndicator(
      onRefresh: () => active == null
          ? ref.read(deviceControllerProvider.notifier).loadDevices()
          : ref.read(deviceControllerProvider.notifier).refreshStatus(),
      child: ListView(
          padding: const EdgeInsets.all(16),
          physics: const AlwaysScrollableScrollPhysics(),
          children: [
            ClipRRect(
                borderRadius: BorderRadius.circular(24),
                child: SizedBox(
                    height: 242,
                    child: Stack(
                      fit: StackFit.expand,
                      children: [
                        PageView.builder(
                            controller: _pages,
                            itemCount: DeskbotMedia.gallery.length,
                            onPageChanged: (value) =>
                                setState(() => _photo = value),
                            itemBuilder: (_, index) => Image.asset(
                                DeskbotMedia.gallery[index].assetPath,
                                fit: BoxFit.cover)),
                        const IgnorePointer(
                            child: DecoratedBox(
                                decoration: BoxDecoration(
                                    gradient: LinearGradient(
                                        begin: Alignment.topCenter,
                                        end: Alignment.bottomCenter,
                                        colors: [
                              Color(0x66000000),
                              Colors.transparent,
                              Color(0xD9000000)
                            ])))),
                        Positioned(
                            left: 18,
                            top: 18,
                            child: DecoratedBox(
                                decoration: BoxDecoration(
                                    color: const Color(0xAA111115),
                                    borderRadius: BorderRadius.circular(20)),
                                child: Padding(
                                    padding: const EdgeInsets.symmetric(
                                        horizontal: 12, vertical: 7),
                                    child: Row(children: [
                                      Icon(Icons.circle,
                                          size: 9,
                                          color: online
                                              ? Colors.greenAccent
                                              : Colors.white70),
                                      const SizedBox(width: 7),
                                      Text(status,
                                          style: const TextStyle(
                                              color: Colors.white,
                                              fontWeight: FontWeight.w600)),
                                    ])))),
                        Positioned(
                            left: 20,
                            bottom: 34,
                            child: Text(active?.name ?? 'Nemo',
                                style: const TextStyle(
                                    color: Colors.white,
                                    fontSize: 30,
                                    fontWeight: FontWeight.w800))),
                        Positioned(
                            right: 16,
                            bottom: 18,
                            child: Row(
                                children: List.generate(
                                    DeskbotMedia.gallery.length,
                                    (i) => AnimatedContainer(
                                        duration:
                                            const Duration(milliseconds: 180),
                                        width: i == _photo ? 14 : 5,
                                        height: 5,
                                        margin: const EdgeInsets.only(left: 4),
                                        decoration: BoxDecoration(
                                            color: i == _photo
                                                ? Colors.white
                                                : Colors.white54,
                                            borderRadius:
                                                BorderRadius.circular(4)))))),
                      ],
                    ))),
            const SizedBox(height: 14),
            if (active == null)
              FilledButton.icon(
                  onPressed: () => context.push('/pair'),
                  icon: const Icon(CupertinoIcons.qrcode_viewfinder),
                  label: const Text('Ghép nối Deskbot'))
            else ...[
              Card(
                  child: Padding(
                      padding: const EdgeInsets.all(16),
                      child: Column(
                          crossAxisAlignment: CrossAxisAlignment.start,
                          children: [
                            const Text('Hiện tại',
                                style: TextStyle(
                                    fontSize: 18, fontWeight: FontWeight.w700)),
                            const SizedBox(height: 10),
                            Row(children: [
                              const Icon(CupertinoIcons.waveform_path,
                                  color: NemoTheme.accent),
                              const SizedBox(width: 10),
                              Expanded(
                                  child: Text(voice,
                                      style: const TextStyle(
                                          fontSize: 16,
                                          fontWeight: FontWeight.w600))),
                              if (online &&
                                  battery is num &&
                                  battery >= 0 &&
                                  battery <= 100)
                                Text('${battery.toInt()}%'),
                            ]),
                            if (online) ...[
                              const Divider(height: 24),
                              Wrap(spacing: 12, runSpacing: 8, children: [
                                if (t['sd_mounted'] is bool)
                                  Chip(
                                      avatar: const Icon(Icons.sd_card_outlined,
                                          size: 17),
                                      label: Text(t['sd_mounted'] == true
                                          ? 'SD sẵn sàng'
                                          : 'Chưa có SD')),
                                if (theme is String &&
                                    NemoTheme.eyeThemeLabels.containsKey(theme))
                                  Chip(
                                      avatar: const Icon(
                                          Icons.visibility_outlined,
                                          size: 17),
                                      label: Text(
                                          NemoTheme.eyeThemeLabels[theme]!)),
                                if (t['ble_ios_connected'] == true)
                                  const Chip(
                                      avatar: Icon(CupertinoIcons.bluetooth,
                                          size: 17),
                                      label: Text('iPhone')),
                              ]),
                              if (currentScenario is String &&
                                  currentScenario.isNotEmpty &&
                                  !['idle', 'none'].contains(currentScenario))
                                Text(ScenarioCatalog.displayTitle(
                                    currentScenario))
                              else if (_lastScenario != null)
                                Text(
                                    'Vừa chọn: ${ScenarioCatalog.displayTitle(_lastScenario!)}',
                                    maxLines: 1,
                                    overflow: TextOverflow.ellipsis),
                            ],
                          ]))),
              const SizedBox(height: 12),
              const Text('Thao tác nhanh',
                  style: TextStyle(fontSize: 18, fontWeight: FontWeight.w700)),
              const SizedBox(height: 8),
              Row(children: [
                Expanded(
                    child: FilledButton.icon(
                        onPressed: online && !_busy ? () => _run(false) : null,
                        icon: const Icon(CupertinoIcons.shuffle),
                        label:
                            Text(_busy ? 'Đang gửi' : 'Kịch bản ngẫu nhiên'))),
                const SizedBox(width: 8),
                IconButton.outlined(
                    tooltip: 'Dừng kịch bản',
                    onPressed: online && !_busy ? () => _run(true) : null,
                    icon: const Icon(CupertinoIcons.stop_fill)),
              ]),
              const SizedBox(height: 8),
              Card(
                  child: ListTile(
                      leading: const Icon(CupertinoIcons.music_note_2),
                      title: const Text('Thông báo & nhạc'),
                      trailing: const Icon(CupertinoIcons.chevron_right),
                      onTap: () => context.push('/bridge'))),
              const SizedBox(height: 10),
              Card(
                  child: ListTile(
                      leading: const Icon(CupertinoIcons.arrow_down_circle),
                      title: const Text('Cập nhật firmware'),
                      trailing: const Icon(CupertinoIcons.chevron_right),
                      onTap: device.activeDeviceId == null
                          ? null
                          : () => context.push(
                              '/ota/${Uri.encodeComponent(device.activeDeviceId!)}'))),
              const SizedBox(height: 10),
              Card(
                  child: ListTile(
                      leading: const Icon(CupertinoIcons.refresh),
                      title: const Text('Làm mới kết nối'),
                      onTap: () async {
                        await ref.read(wsClientProvider).onAppResumed();
                        if (mounted)
                          await ref
                              .read(deviceControllerProvider.notifier)
                              .refreshStatus();
                      })),
            ],
          ]),
    );
  }
}
