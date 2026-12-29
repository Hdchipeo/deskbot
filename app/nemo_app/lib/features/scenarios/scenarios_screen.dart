import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/config/app_config.dart';
import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';
import 'graphics_v2_catalog.dart';
import 'scenario_catalog.dart';

class ScenariosScreen extends ConsumerStatefulWidget {
  const ScenariosScreen({super.key, this.allowGraphicsV2Override});

  /// Optional override strictly for admin/dev previews and automated tests.
  /// Consumer builds default to `false` unless both release/admin flag and
  /// active device capability (`graphics_v2_enabled`) allow it.
  final bool? allowGraphicsV2Override;

  @override
  ConsumerState<ScenariosScreen> createState() => _ScenariosScreenState();
}

class _ScenariosScreenState extends ConsumerState<ScenariosScreen> {
  final _searchCtrl = TextEditingController();
  String _selectedCat = 'all';
  int _catalogMode = 0; // 0 = Library50 (default), 1 = Graphics V2 (100/40/80)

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
    Future.microtask(
        () => ref.read(scenariosControllerProvider.notifier).ensureLoaded());
  }

  @override
  void dispose() {
    _searchCtrl.dispose();
    super.dispose();
  }

  Future<void> _loadScenarios() async {
    if (!mounted) return;
    await ref.read(scenariosControllerProvider.notifier).refresh();
  }

  Future<void> _play(String name, String title) async {
    try {
      final ok =
          await ref.read(scenariosControllerProvider.notifier).play(name);
      if (mounted && ok) {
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
      await ref.read(scenariosControllerProvider.notifier).stop();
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
    final devState = ref.watch(deviceControllerProvider);
    final wsConnected = devState.ready;
    final activeDevice = devState.activeDevice;
    final showGraphicsV2 = widget.allowGraphicsV2Override ??
        ((AppConfig.graphicsV2ConsumerRelease ||
                AppConfig.graphicsV2AdminPreview) &&
            (activeDevice?.graphicsV2Enabled == true));
    final effectiveMode = showGraphicsV2 ? _catalogMode : 0;
    final scState = ref.watch(scenariosControllerProvider);
    ref.listen<bool>(
      deviceControllerProvider.select((s) => s.ready),
      (prev, next) {
        if (next && !scState.loaded) {
          ref.read(scenariosControllerProvider.notifier).ensureLoaded();
        }
      },
    );
    final scenarios = scState.items;
    final rawQ = _searchCtrl.text.trim();
    final foldedQ = ScenarioCatalog.foldDiacritics(rawQ);

    final categoryCounts = <String, int>{'all': scenarios.length};
    for (final item in scenarios) {
      final cat = (item['category'] ?? 'built-in').toString();
      categoryCounts[cat] = (categoryCounts[cat] ?? 0) + 1;
    }
    final categories = categoryCounts.keys.toList();

    final filtered = scenarios.where((item) {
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
        if (showGraphicsV2)
          Padding(
            padding: const EdgeInsets.fromLTRB(16, 10, 16, 4),
            child: SizedBox(
              width: double.infinity,
              child: CupertinoSlidingSegmentedControl<int>(
                groupValue: effectiveMode,
                children: const {
                  0: Padding(
                    padding: EdgeInsets.symmetric(horizontal: 10, vertical: 6),
                    child: Text('Library50', style: TextStyle(fontSize: 13)),
                  ),
                  1: Padding(
                    padding: EdgeInsets.symmetric(horizontal: 10, vertical: 6),
                    child: Text('Graphics V2', style: TextStyle(fontSize: 13)),
                  ),
                },
                onValueChanged: (v) {
                  if (v == null) return;
                  setState(() => _catalogMode = v);
                  final selectedId =
                      ref.read(deviceControllerProvider.notifier).selectedId;
                  ref
                      .read(graphicsV2ControllerProvider.notifier)
                      .bindDevice(selectedId);
                },
              ),
            ),
          ),
        if (effectiveMode == 1)
          const Expanded(child: _GraphicsV2CatalogView())
        else ...[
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
        if (scState.loading) const LinearProgressIndicator(color: NemoTheme.accent),
        if (scState.error != null)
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
                scState.error!,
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
              : RefreshIndicator(
                  onRefresh: _loadScenarios,
                  child: ListView.separated(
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
                    final isPlaying = scState.playingName == rawName;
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
        ),
        ],
      ],
    );
  }
}

class _GraphicsV2CatalogView extends ConsumerWidget {
  const _GraphicsV2CatalogView();

  @override
  Widget build(BuildContext context, WidgetRef ref) {
    final st = ref.watch(graphicsV2ControllerProvider);
    final ctrl = ref.read(graphicsV2ControllerProvider.notifier);
    final q = st.searchQuery.trim().toLowerCase();
    final items = GraphicsV2CatalogData.featuredItems.where((it) {
      if (st.filterStatus != 'all' && it.reviewStatus != st.filterStatus) {
        return false;
      }
      if (q.isNotEmpty &&
          !it.id.toLowerCase().contains(q) &&
          !it.titleVi.toLowerCase().contains(q)) {
        return false;
      }
      return true;
    }).toList();

    return ListView(
      padding: const EdgeInsets.fromLTRB(16, 8, 16, 24),
      children: [
        Card(
          child: Padding(
            padding: const EdgeInsets.all(14),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Row(
                  children: [
                    const Expanded(
                      child: Text(
                        'P5-F RC1 · ${GraphicsV2CatalogData.propsTotal} props / ${GraphicsV2CatalogData.animationsActive} anims / ${GraphicsV2CatalogData.foleyTotal} Foley',
                        style: TextStyle(fontWeight: FontWeight.w600, fontSize: 13),
                      ),
                    ),
                    Chip(
                      label: Text('V2: ${st.defaultRuntimeV2}',
                          style: const TextStyle(fontSize: 11)),
                      visualDensity: VisualDensity.compact,
                    ),
                  ],
                ),
                const SizedBox(height: 6),
                const Text(
                  'Xem trước trên ứng dụng không phải FPS phần cứng DB-001 (Rev.12.2 Gate 12 FPS: FAIL / HOLD tới P7). Chỉ asset approved mới được publish staging.',
                  style: TextStyle(fontSize: 12, color: NemoTheme.inkMuted),
                ),
                const SizedBox(height: 8),
                Wrap(
                  spacing: 6,
                  children: [
                    for (final f in const ['all', 'approved', 'review_required'])
                      ChoiceChip(
                        label: Text(f == 'all'
                            ? 'Tất cả'
                            : (f == 'approved' ? 'approved' : 'review_required')),
                        selected: st.filterStatus == f,
                        onSelected: (_) => ctrl.setFilter(f),
                      ),
                  ],
                ),
                const SizedBox(height: 8),
                Row(
                  children: [
                    Text('Voice ducking: ${st.voiceDuckDb.round()} dB',
                        style: const TextStyle(fontSize: 12)),
                    Expanded(
                      child: Slider(
                        min: -30,
                        max: 0,
                        value: st.voiceDuckDb,
                        onChanged: ctrl.setVoiceDuckDb,
                      ),
                    ),
                  ],
                ),
                Text(
                  'Staging: ${st.stagingState} · rev=${st.revision} · PSRAM ≤ ${GraphicsV2CatalogData.psramCeilingRing2Kib} KiB (reserve ≥ ${GraphicsV2CatalogData.psramReserveKib} KiB)',
                  style: const TextStyle(fontSize: 11, color: NemoTheme.inkMuted),
                ),
                if (st.lastError != null) ...[
                  const SizedBox(height: 6),
                  Text(st.lastError!,
                      style: const TextStyle(fontSize: 12, color: Colors.redAccent)),
                ],
              ],
            ),
          ),
        ),
        const SizedBox(height: 8),
        for (final item in items)
          Card(
            child: ListTile(
              title: Text(item.titleVi,
                  style: const TextStyle(fontWeight: FontWeight.w600)),
              subtitle: Text(
                '${item.id} · ${item.durationMs} ms · ${item.psramRing2Kib > 0 ? "${item.psramRing2Kib} KiB" : "eye-only"}${item.isApproved ? "" : " · Khóa publish"}',
                style: const TextStyle(fontSize: 12),
              ),
              leading: Chip(
                label: Text(
                  item.isApproved ? 'Đã duyệt' : 'Chờ duyệt',
                  style: const TextStyle(fontSize: 10),
                ),
                visualDensity: VisualDensity.compact,
              ),
              trailing: Switch(
                value: st.enabledIds.contains(item.id),
                onChanged: (_) => ctrl.toggleScenarioEnabled(item.id),
              ),
            ),
          ),
      ],
    );
  }
}
