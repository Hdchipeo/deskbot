import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';
import 'scenario_catalog.dart';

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
    if (!mounted || !ref.read(deviceControllerProvider).ready) return;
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
          ? ((data['sd_families'] ?? data['scenarios'] ?? data['items'])
                  as List? ??
              const [])
          : (data is List ? data : const []);
      if (!mounted) return;
      setState(() {
        _scenarios = rawList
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
        _loading = false;
      });
    } catch (_) {
      if (!mounted) return;
      setState(() {
        _loading = false;
        _statusMsg = 'Thiết bị đang ngoại tuyến hoặc chưa tải được kịch bản.';
      });
    }
  }

  Future<void> _play(String name, String title) async {
    try {
      await ref
          .read(deviceControllerProvider.notifier)
          .sendRpc('play_scenario', params: {'name': name});
      if (mounted) {
        setState(() => _playingName = name);
        ScaffoldMessenger.of(context).showSnackBar(
          SnackBar(content: Text('Đang phát: $title')),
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
      await ref
          .read(deviceControllerProvider.notifier)
          .sendRpc('stop_scenario');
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
    if (c.contains('holiday')) {
      return (const Color(0xFFFFEFE6), const Color(0xFF9A3500));
    }
    if (c.contains('weather')) {
      return (const Color(0xFFE6F4FF), const Color(0xFF165B8A));
    }
    if (c.contains('work')) {
      return (const Color(0xFFEEEAFF), const Color(0xFF4B3796));
    }
    return (const Color(0xFFFFF0E4), const Color(0xFF9A410F));
  }

  @override
  Widget build(BuildContext context) {
    final wsConnected = ref.watch(deviceControllerProvider).ready;
    final rawQ = _searchCtrl.text.trim();
    final foldedQ = ScenarioCatalog.foldDiacritics(rawQ);

    final categoryCounts = <String, int>{'all': _scenarios.length};
    for (final item in _scenarios) {
      final cat = (item['category'] ?? 'built-in').toString();
      categoryCounts[cat] = (categoryCounts[cat] ?? 0) + 1;
    }
    final categories = categoryCounts.keys.toList();

    final filtered = _scenarios.where((item) {
      final rawName = (item['name'] ?? '').toString();
      final title = (item['display_title'] ??
              ScenarioCatalog.displayTitle(rawName))
          .toString();
      final cat = (item['category'] ?? 'built-in').toString();
      final catLabel = _catLabels[cat] ?? cat;

      if (_selectedCat != 'all' && cat != _selectedCat) return false;
      if (foldedQ.isEmpty) return true;

      return ScenarioCatalog.foldDiacritics(title).contains(foldedQ) ||
          ScenarioCatalog.foldDiacritics(catLabel).contains(foldedQ) ||
          rawName.toLowerCase().contains(foldedQ);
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
                  textInputAction: TextInputAction.search,
                  decoration: InputDecoration(
                    hintText: 'Tìm kịch bản (VD: chào, nhạc, tết...)',
                    prefixIcon: const Icon(CupertinoIcons.search, size: 19),
                    suffixIcon: rawQ.isEmpty
                        ? null
                        : IconButton(
                            tooltip: 'Xóa tìm kiếm',
                            onPressed: () {
                              _searchCtrl.clear();
                              setState(() {});
                            },
                            icon: const Icon(
                              CupertinoIcons.clear_circled_solid,
                              size: 18,
                              color: NemoTheme.inkMuted,
                            ),
                          ),
                    isDense: true,
                  ),
                ),
              ),
              const SizedBox(width: 8),
              IconButton.outlined(
                tooltip: 'Dừng kịch bản',
                onPressed: wsConnected ? _stop : null,
                icon: const Icon(CupertinoIcons.stop_fill, size: 17),
              ),
              const SizedBox(width: 6),
              IconButton.outlined(
                tooltip: 'Tải lại danh sách',
                onPressed: _loadScenarios,
                icon: const Icon(CupertinoIcons.arrow_clockwise, size: 17),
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
                final count = categoryCounts[cat] ?? 0;
                final label = _catLabels[cat] ?? cat;
                return Padding(
                  padding: const EdgeInsets.only(right: 8),
                  child: ChoiceChip(
                    label: Text('$label ($count)'),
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
              child: Text(
                _statusMsg!,
                style: const TextStyle(color: NemoTheme.warnInk, fontSize: 13),
              ),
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
                        const Icon(
                          CupertinoIcons.film,
                          size: 40,
                          color: NemoTheme.inkMuted,
                        ),
                        const SizedBox(height: 10),
                        Text(
                          rawQ.isNotEmpty
                              ? 'Không tìm thấy kịch bản phù hợp với "$rawQ".'
                              : 'Chưa có kịch bản nào hoặc Deskbot đang ngoại tuyến.',
                          textAlign: TextAlign.center,
                          style: const TextStyle(color: NemoTheme.inkMuted),
                        ),
                        const SizedBox(height: 12),
                        OutlinedButton.icon(
                          onPressed: rawQ.isNotEmpty
                              ? () {
                                  _searchCtrl.clear();
                                  setState(() => _selectedCat = 'all');
                                }
                              : _loadScenarios,
                          icon: Icon(
                            rawQ.isNotEmpty
                                ? CupertinoIcons.clear
                                : CupertinoIcons.arrow_clockwise,
                            size: 17,
                          ),
                          label: Text(
                            rawQ.isNotEmpty ? 'Xóa bộ lọc' : 'Tải danh sách',
                          ),
                        ),
                      ],
                    ),
                  ),
                )
              : ListView.separated(
                  padding: const EdgeInsets.fromLTRB(16, 10, 16, 20),
                  itemCount: filtered.length,
                  separatorBuilder: (_, __) => const SizedBox(height: 10),
                  itemBuilder: (context, idx) {
                    final item = filtered[idx];
                    final rawName = (item['name'] ?? 'unknown').toString();
                    final title = (item['display_title'] ??
                            ScenarioCatalog.displayTitle(rawName))
                        .toString();
                    final category = (item['category'] ?? 'built-in').toString();
                    final catLabel = _catLabels[category] ?? category;
                    final isPlaying = _playingName == rawName;
                    final (toneBg, toneFg) = _toneColors(category);

                    return InkWell(
                      borderRadius: BorderRadius.circular(18),
                      onTap: wsConnected
                          ? () => isPlaying ? _stop() : _play(rawName, title)
                          : null,
                      child: Container(
                        padding: const EdgeInsets.all(14),
                        decoration: BoxDecoration(
                          color: isPlaying
                              ? NemoTheme.accentSoft
                              : NemoTheme.canvas,
                          borderRadius: BorderRadius.circular(18),
                          border: Border.all(
                            color:
                                isPlaying ? NemoTheme.accent : NemoTheme.border,
                            width: isPlaying ? 1.8 : 1,
                          ),
                        ),
                        child: Row(
                          children: [
                            Container(
                              width: 42,
                              height: 42,
                              decoration: BoxDecoration(
                                color: isPlaying ? NemoTheme.accent : toneBg,
                                borderRadius: BorderRadius.circular(12),
                              ),
                              child: Icon(
                                isPlaying
                                    ? CupertinoIcons.waveform
                                    : ScenarioCatalog.categoryIcon(category),
                                size: 20,
                                color: isPlaying ? Colors.white : toneFg,
                              ),
                            ),
                            const SizedBox(width: 12),
                            Expanded(
                              child: Column(
                                crossAxisAlignment: CrossAxisAlignment.start,
                                children: [
                                  Text(
                                    title,
                                    maxLines: 1,
                                    overflow: TextOverflow.ellipsis,
                                    style: const TextStyle(
                                      fontWeight: FontWeight.w700,
                                      fontSize: 15,
                                      color: NemoTheme.ink,
                                    ),
                                  ),
                                  const SizedBox(height: 5),
                                  Row(
                                    children: [
                                      Container(
                                        padding: const EdgeInsets.symmetric(
                                          horizontal: 8,
                                          vertical: 2,
                                        ),
                                        decoration: BoxDecoration(
                                          color: toneBg,
                                          borderRadius:
                                              BorderRadius.circular(999),
                                        ),
                                        child: Text(
                                          catLabel,
                                          style: TextStyle(
                                            fontSize: 11,
                                            fontWeight: FontWeight.w600,
                                            color: toneFg,
                                          ),
                                        ),
                                      ),
                                      if (isPlaying) ...[
                                        const SizedBox(width: 8),
                                        const Text(
                                          'Đang phát',
                                          style: TextStyle(
                                            fontSize: 11.5,
                                            fontWeight: FontWeight.w700,
                                            color: NemoTheme.accentDeep,
                                          ),
                                        ),
                                      ],
                                    ],
                                  ),
                                ],
                              ),
                            ),
                            const SizedBox(width: 10),
                            FilledButton.icon(
                              onPressed: wsConnected
                                  ? () => isPlaying
                                      ? _stop()
                                      : _play(rawName, title)
                                  : null,
                              style: isPlaying
                                  ? FilledButton.styleFrom(
                                      backgroundColor: NemoTheme.obsidian,
                                    )
                                  : null,
                              icon: Icon(
                                isPlaying
                                    ? CupertinoIcons.stop_fill
                                    : CupertinoIcons.play_fill,
                                size: 15,
                              ),
                              label: Text(isPlaying ? 'Dừng' : 'Phát'),
                            ),
                          ],
                        ),
                      ),
                    );
                  },
                ),
        ),
      ],
    );
  }
}
