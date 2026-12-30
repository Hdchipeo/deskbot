import 'dart:math';

import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/network/ws_client.dart';
import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';
import '../quick_start/quick_start_controller.dart';
import '../quick_start/quick_start_section.dart';
import 'nemo_home_widgets.dart';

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
    final QuickStartScope? scope =
        (active != null &&
                active.quickStartEnabled &&
                userId != null &&
                epoch != null)
            ? (
                userId: userId,
                deviceId: active.deviceId,
                ownershipVersion: epoch,
              )
            : null;
    // Separate stable v1.1.1 presentation from Quick Start API permissions:
    // never fall back to StandardDashboardScreen when progress is unavailable.
    final viewKey =
        (userId, active?.deviceId, epoch, active?.quickStartEnabled);
    return _QuickStartDashboard(key: ValueKey(viewKey), scope: scope);
  }
}

class _QuickStartDashboard extends ConsumerStatefulWidget {
  const _QuickStartDashboard({super.key, this.scope});

  final QuickStartScope? scope;

  @override
  ConsumerState<_QuickStartDashboard> createState() =>
      _QuickStartDashboardState();
}

class _QuickStartDashboardState extends ConsumerState<_QuickStartDashboard> {
  bool _busy = false;
  String? _lastPlayed;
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
        if (current()) setState(() => _lastPlayed = null);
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
        final choices =
            available.where((name) => name != _lastPlayed).toList();
        final options = choices.isEmpty ? available : choices;
        if (options.isEmpty) throw StateError('No scenarios');
        final name = options[Random().nextInt(options.length)];
        final ok = await scenariosCtrl.play(name);
        if (!ok) throw StateError('Play failed');
        if (current()) setState(() => _lastPlayed = name);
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
          _lastPlayed = null;
        });
      },
    );

    final t = device.telemetry;
    final active = device.activeDevice;
    final scope = widget.scope;
    final online = device.ready;
    final connecting = !online && device.wsState == WsConnectionState.connecting;
    final statusLabel = online
        ? 'Trực tuyến'
        : connecting
            ? 'Đang kết nối'
            : active == null
                ? 'Chưa kết nối'
                : 'Ngoại tuyến';

    final activityLabel = !online
        ? (connecting ? 'Đang kết nối lại…' : 'Chưa có dữ liệu mới')
        : switch (t['voice_state']) {
            'speaking' => 'Nemo đang nói',
            'listening' => 'Nemo đang lắng nghe',
            'connecting' => 'Đang mở hội thoại',
            'idle' || 'sleeping' => 'Hội thoại đang nghỉ',
            _ => 'Chưa rõ trạng thái hội thoại',
          };

    final power = NemoPowerStatus.fromTelemetry(t, online: online);
    final rawScenario = switch (t['scenario']) {
      final String name => name.trim(),
      _ => null,
    };
    final runningScenario = online &&
            rawScenario != null &&
            rawScenario.isNotEmpty &&
            !const {'idle', 'none'}.contains(rawScenario)
        ? rawScenario
        : null;

    return RefreshIndicator(
      onRefresh: () => active == null
          ? ref.read(deviceControllerProvider.notifier).loadDevices()
          : ref.read(deviceControllerProvider.notifier).refreshStatus(),
      child: LayoutBuilder(
        builder: (context, constraints) {
          final width = constraints.maxWidth;
          final twoColumn = width >= 840;
          final pad = width >= 700 ? 24.0 : 16.0;

          final hero = NemoHomeHeroCard(
            name: active?.name ?? 'Nemo',
            statusLabel: statusLabel,
            online: online,
            connecting: connecting,
            activityLabel: activityLabel,
            power: power,
            runningScenario: runningScenario,
            telemetry: t,
            busy: _busy,
            hasDevice: active != null,
            imageHeight: width >= 600 ? 256 : 196,
            onPlay: () => _run(false),
            onStop: () => _run(true),
          );

          final discover = QuickStartSection(
            key: ValueKey(scope),
            scope: scope,
            hasDevices: device.devices.isNotEmpty,
          );

          return SingleChildScrollView(
            physics: const AlwaysScrollableScrollPhysics(),
            padding: EdgeInsets.all(pad),
            child: Center(
              child: ConstrainedBox(
                constraints: BoxConstraints(
                  maxWidth: twoColumn ? NemoTheme.maxContentWidth : 680,
                ),
                child: twoColumn
                    ? Row(
                        crossAxisAlignment: CrossAxisAlignment.start,
                        children: [
                          Expanded(flex: 5, child: hero),
                          const SizedBox(width: 24),
                          Expanded(flex: 7, child: discover),
                        ],
                      )
                    : Column(
                        crossAxisAlignment: CrossAxisAlignment.stretch,
                        children: [
                          hero,
                          const SizedBox(height: 24),
                          discover,
                        ],
                      ),
              ),
            ),
          );
        },
      ),
    );
  }
}
