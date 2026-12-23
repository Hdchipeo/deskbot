import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../features/pairing/device_controller.dart';
import 'scenario_catalog.dart';

class ScenariosState {
  const ScenariosState({
    this.items = const [],
    this.loaded = false,
    this.loading = false,
    this.error,
    this.playingName,
  });

  final List<Map<String, dynamic>> items;
  final bool loaded;
  final bool loading;
  final String? error;
  final String? playingName;

  ScenariosState copyWith({
    List<Map<String, dynamic>>? items,
    bool? loaded,
    bool? loading,
    String? error,
    bool clearError = false,
    String? playingName,
    bool clearPlaying = false,
  }) =>
      ScenariosState(
        items: items ?? this.items,
        loaded: loaded ?? this.loaded,
        loading: loading ?? this.loading,
        error: clearError ? null : (error ?? this.error),
        playingName: clearPlaying ? null : (playingName ?? this.playingName),
      );
}

class ScenariosController extends StateNotifier<ScenariosState> {
  ScenariosController({
    required DeviceController deviceCtrl,
    required this.boundDeviceId,
  })  : _deviceCtrl = deviceCtrl,
        super(const ScenariosState());

  final DeviceController _deviceCtrl;
  final String? boundDeviceId;

  bool get _isCurrent =>
      mounted && boundDeviceId != null && boundDeviceId == _deviceCtrl.selectedId;

  Future<void> ensureLoaded() async {
    if (state.loaded || state.loading) return;
    if (!_isCurrent || !_deviceCtrl.state.ready) return;
    await refresh();
  }

  Future<void> refresh() async {
    if (!_isCurrent || !_deviceCtrl.state.ready || state.loading) return;
    state = state.copyWith(loading: true, clearError: true);
    try {
      final reply = await _deviceCtrl
          .sendRpc('list_scenarios', params: {'category': 'all'});
      if (!_isCurrent) return;
      if (reply['ok'] != true) {
        throw StateError('list_scenarios failed');
      }
      final data = reply['data'];
      final rawList = (data is Map)
          ? ((data['sd_families'] ?? data['scenarios'] ?? data['items'])
                  as List? ??
              const [])
          : (data is List ? data : const []);

      final parsed = rawList
          .map<Map<String, dynamic>>((e) {
            if (e is Map) {
              final map = Map<String, dynamic>.from(e);
              final name = (map['name'] ?? map['family'] ?? '').toString();
              final cat = (map['category'] ?? 'built-in').toString();
              final serverTitle = map['title']?.toString();
              return {
                ...map,
                'name': name,
                'category': cat,
                'display_title': ScenarioCatalog.displayTitle(
                  name,
                  serverTitle: serverTitle,
                ),
              };
            }
            final name = e.toString();
            return <String, dynamic>{
              'name': name,
              'category': 'built-in',
              'display_title': ScenarioCatalog.displayTitle(name),
            };
          })
          .where((m) => (m['name'] as String).isNotEmpty)
          .toList();

      state = state.copyWith(
        items: parsed,
        loaded: true,
        loading: false,
        clearError: true,
      );
    } catch (_) {
      if (!_isCurrent) return;
      state = state.copyWith(
        loading: false,
        error: 'Thiết bị đang ngoại tuyến hoặc chưa tải được kịch bản.',
      );
    }
  }

  Future<bool> play(String name) async {
    if (!_isCurrent || !_deviceCtrl.state.ready) return false;
    final reply =
        await _deviceCtrl.sendRpc('play_scenario', params: {'name': name});
    if (!_isCurrent) return false;
    if (reply['ok'] != true) return false;
    state = state.copyWith(playingName: name);
    return true;
  }

  Future<bool> stop() async {
    if (!_isCurrent || !_deviceCtrl.state.ready) return false;
    final reply = await _deviceCtrl.sendRpc('stop_scenario');
    if (!_isCurrent) return false;
    if (reply['ok'] != true) return false;
    state = state.copyWith(clearPlaying: true);
    return true;
  }
}
