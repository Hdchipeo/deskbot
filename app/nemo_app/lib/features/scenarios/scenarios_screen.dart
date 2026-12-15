import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/network/ws_client.dart';
import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';
import '../pairing/device_controller.dart';

class ScenariosScreen extends ConsumerStatefulWidget {
  const ScenariosScreen({super.key});

  @override
  ConsumerState<ScenariosScreen> createState() => _ScenariosScreenState();
}

class _ScenariosScreenState extends ConsumerState<ScenariosScreen> {
  final _searchCtrl = TextEditingController();
  List<Map<String, dynamic>> _scenarios = const [];
  String _selectedCat = 'all';
  String? _playingName;
  bool _loading = false;
  String? _statusMsg;

  static const Map<String, String> _catLabels = {
    'all': 'Tất cả',
    'holiday': 'Lễ hội',
    'music': 'Âm nhạc',
    'food': 'Ăn uống',
    'relax': 'Thư giãn',
    'work_search': 'Làm việc',
    'weather': 'Thời tiết',
    'idle_play': 'Giải trí',
    'utility': 'Tiện ích',
    'built-in': 'Cơ bản',
  };

  @override
  void initState() {
    super.initState();
    Future.microtask(_loadScenarios);
  }

  @override
  void dispose() {
    _searchCtrl.dispose();
    super.dispose();
  }

  Future<void> _loadScenarios() async {
    setState(() {
      _loading = true;
      _statusMsg = null;
    });
    try {
      final reply = await ref
          .read(deviceControllerProvider.notifier)
          .sendRpc('list_scenarios', params: {'category': 'all'});
      final data = reply['data'];
      final rawList = (data is Map)
          ? ((data['sd_families'] ?? data['scenarios'] ?? data['items']) as List? ?? const [])
          : (data is List ? data : const []);
      if (!mounted) return;
      setState(() {
        _scenarios = rawList.map<Map<String, dynamic>>((e) {
          if (e is Map) {
            final map = Map<String, dynamic>.from(e);
            final name = (map['name'] ?? map['family'] ?? '').toString();
            final cat = (map['category'] ?? 'built-in').toString();
            return {...map, 'name': name, 'category': cat};
          }
          return <String, dynamic>{'name': e.toString(), 'category': 'built-in'};
        }).where((m) => (m['name'] as String).isNotEmpty).toList();
        _loading = false;
      });
    } catch (e) {
      if (!mounted) return;
      setState(() {
        _loading = false;
        _statusMsg = 'Thiết bị đang ngoại tuyến hoặc chưa tải được kịch bản.';
      });
    }
  }

  Future<void> _play(String name) async {
    try {
      await ref
          .read(deviceControllerProvider.notifier)
          .sendRpc('play_scenario', params: {'name': name});
      if (mounted) {
        setState(() => _playingName = name);
        ScaffoldMessenger.of(context).showSnackBar(
          SnackBar(content: Text('Đang phát kịch bản: $name')),
        );
      }
    } catch (e) {
      if (mounted) {
        ScaffoldMessenger.of(context).showSnackBar(
          SnackBar(content: Text('Lỗi phát kịch bản: $e')),
        );
      }
    }
  }

  Future<void> _stop() async {
    try {
      await ref.read(deviceControllerProvider.notifier).sendRpc('stop_scenario');
      if (mounted) setState(() => _playingName = null);
    } catch (_) {}
  }

  (Color bg, Color fg) _toneColors(String cat) {
    final c = cat.toLowerCase();
    if (c.contains('music') || c.contains('dance')) {
      return (const Color(0xFFE8EDFF), const Color(0xFF304B93));
    }
    if (c.contains('calm') || c.contains('sleep') || c.contains('relax')) {
      return (const Color(0xFFE1F3EE), const Color(0xFF1B6659));
    }
    if (c.contains('social') || c.contains('greet') || c.contains('emotion')) {
      return (const Color(0xFFFFEAF1), const Color(0xFF8C3157));
    }
    return (const Color(0xFFFFF0E4), const Color(0xFF9A410F));
  }

  @override
  Widget build(BuildContext context) {
    ref.listen<DeviceState>(deviceControllerProvider, (prev, next) {
      if (next.wsState == WsConnectionState.connected &&
          prev?.wsState != WsConnectionState.connected &&
          _scenarios.isEmpty &&
          !_loading) {
        _loadScenarios();
      }
    });
    final wsConnected = ref.watch(deviceControllerProvider).wsState == WsConnectionState.connected;
    final q = _searchCtrl.text.trim().toLowerCase();
    final categories = <String>{
      'all',
      ..._scenarios.map((e) => (e['category'] ?? 'built-in').toString()),
    };

    final filtered = _scenarios.where((item) {
      final name = (item['name'] ?? '').toString().toLowerCase();
      final cat = (item['category'] ?? 'built-in').toString();
      if (_selectedCat != 'all' && cat != _selectedCat) return false;
      if (q.isEmpty) return true;
      return name.contains(q) || cat.toLowerCase().contains(q);
    }).toList();

    return Column(
      children: [
        Padding(
          padding: const EdgeInsets.fromLTRB(16, 12, 16, 8),
          child: Row(
            children: [
              Expanded(
                child: TextField(
                  controller: _searchCtrl,
                  onChanged: (_) => setState(() {}),
                  decoration: const InputDecoration(
                    hintText: 'Tìm kịch bản (VD: celebrate, breakfast...)',
                    prefixIcon: Icon(CupertinoIcons.search, size: 19),
                    isDense: true,
                  ),
                ),
              ),
              const SizedBox(width: 8),
              OutlinedButton(
                onPressed: wsConnected ? _stop : null,
                child: const Icon(CupertinoIcons.stop_fill, size: 17),
              ),
              const SizedBox(width: 6),
              OutlinedButton(
                onPressed: _loadScenarios,
                child: const Icon(CupertinoIcons.arrow_clockwise, size: 17),
              ),
            ],
          ),
        ),
        if (categories.length > 1)
          SingleChildScrollView(
            scrollDirection: Axis.horizontal,
            padding: const EdgeInsets.symmetric(horizontal: 16, vertical: 4),
            child: Row(
              children: categories.map((cat) {
                return Padding(
                  padding: const EdgeInsets.only(right: 8),
                  child: ChoiceChip(
                    label: Text(_catLabels[cat] ?? cat),
                    selected: _selectedCat == cat,
                    onSelected: (_) => setState(() => _selectedCat = cat),
                  ),
                );
              }).toList(),
            ),
          ),
        if (_loading) const LinearProgressIndicator(color: NemoTheme.accent),
        if (_statusMsg != null)
          Padding(
            padding: const EdgeInsets.all(16),
            child: Container(
              padding: const EdgeInsets.all(14),
              decoration: BoxDecoration(
                color: NemoTheme.warnBg,
                borderRadius: BorderRadius.circular(14),
                border: Border.all(color: NemoTheme.warnBorder),
              ),
              child: Text(_statusMsg!, style: const TextStyle(color: NemoTheme.warnInk, fontSize: 13)),
            ),
          ),
        Expanded(
          child: filtered.isEmpty
              ? Center(
                  child: Padding(
                    padding: const EdgeInsets.all(24),
                    child: Column(
                      mainAxisSize: MainAxisSize.min,
                      children: [
                        const Icon(CupertinoIcons.film, size: 40, color: NemoTheme.inkMuted),
                        const SizedBox(height: 10),
                        const Text(
                          'Chưa có kịch bản nào hoặc Deskbot đang ngoại tuyến.',
                          textAlign: TextAlign.center,
                          style: TextStyle(color: NemoTheme.inkMuted),
                        ),
                        const SizedBox(height: 12),
                        OutlinedButton.icon(
                          onPressed: _loadScenarios,
                          icon: const Icon(CupertinoIcons.arrow_clockwise, size: 17),
                          label: const Text('Tải danh sách'),
                        ),
                      ],
                    ),
                  ),
                )
              : ListView.separated(
                  padding: const EdgeInsets.all(16),
                  itemCount: filtered.length,
                  separatorBuilder: (_, __) => const SizedBox(height: 10),
                  itemBuilder: (context, idx) {
                    final item = filtered[idx];
                    final name = (item['name'] ?? 'unknown').toString();
                    final category = (item['category'] ?? 'built-in').toString();
                    final isPlaying = _playingName == name;
                    final (toneBg, toneFg) = _toneColors(category);

                    return Container(
                      padding: const EdgeInsets.all(14),
                      decoration: BoxDecoration(
                        color: NemoTheme.canvas,
                        borderRadius: BorderRadius.circular(18),
                        border: Border.all(
                          color: isPlaying ? NemoTheme.accent : NemoTheme.border,
                          width: isPlaying ? 2 : 1,
                        ),
                      ),
                      child: Row(
                        children: [
                          Expanded(
                            child: Column(
                              crossAxisAlignment: CrossAxisAlignment.start,
                              children: [
                                Container(
                                  padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 3),
                                  decoration: BoxDecoration(
                                    color: toneBg,
                                    borderRadius: BorderRadius.circular(999),
                                  ),
                                  child: Text(
                                    (_catLabels[category] ?? category).toUpperCase(),
                                    style: NemoTheme.monoStyle(size: 9.5, color: toneFg),
                                  ),
                                ),
                                const SizedBox(height: 8),
                                Text(
                                  name,
                                  style: const TextStyle(
                                    fontWeight: FontWeight.w700,
                                    fontSize: 15,
                                    color: NemoTheme.ink,
                                  ),
                                ),
                              ],
                            ),
                          ),
                          const SizedBox(width: 10),
                          FilledButton.icon(
                            onPressed: wsConnected ? () => _play(name) : null,
                            icon: Icon(
                              isPlaying ? CupertinoIcons.waveform : CupertinoIcons.play_fill,
                              size: 16,
                            ),
                            label: Text(isPlaying ? 'Đang phát' : 'Phát'),
                          ),
                        ],
                      ),
                    );
                  },
                ),
        ),
      ],
    );
  }
}
