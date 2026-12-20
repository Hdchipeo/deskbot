import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/models/nemo_models.dart';
import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';

class _MemoryQuickTemplate {
  const _MemoryQuickTemplate({
    required this.label,
    required this.category,
    required this.hint,
  });

  final String label;
  final MemoryCategory category;
  final String hint;
}

class MemoryScreen extends ConsumerStatefulWidget {
  const MemoryScreen({super.key});

  @override
  ConsumerState<MemoryScreen> createState() => _MemoryScreenState();
}

class _MemoryScreenState extends ConsumerState<MemoryScreen> {
  static const Map<MemoryCategory, String> _catLabels = {
    MemoryCategory.profile: 'Hồ sơ',
    MemoryCategory.preference: 'Sở thích',
    MemoryCategory.routine: 'Thói quen',
    MemoryCategory.contact: 'Người thân',
    MemoryCategory.fact: 'Thông tin',
    MemoryCategory.note: 'Ghi chú',
  };

  static const List<_MemoryQuickTemplate> _quickTemplates = [
    _MemoryQuickTemplate(
      label: 'Tên & cách xưng hô',
      category: MemoryCategory.profile,
      hint: 'VD: Mình tên Minh Tâm, hãy gọi mình là Tâm',
    ),
    _MemoryQuickTemplate(
      label: 'Đồ uống yêu thích',
      category: MemoryCategory.preference,
      hint: 'VD: Thích uống cà phê đen ít đường vào buổi sáng',
    ),
    _MemoryQuickTemplate(
      label: 'Giờ làm việc',
      category: MemoryCategory.routine,
      hint: 'VD: Làm việc từ 8h30 đến 17h30, nghỉ trưa lúc 12h',
    ),
    _MemoryQuickTemplate(
      label: 'Sinh nhật người thân',
      category: MemoryCategory.contact,
      hint: 'VD: Sinh nhật mẹ vào ngày 20/10 hàng năm',
    ),
  ];

  MemoryCategory? _filterCategory;

  @override
  void initState() {
    super.initState();
    Future.microtask(() => ref.read(memoryControllerProvider.notifier).load());
  }

  Future<void> _openMemorySheet({
    MemoryItem? existing,
    MemoryCategory? initialCategory,
    String? hintText,
  }) async {
    MemoryCategory cat = existing?.category ?? initialCategory ?? MemoryCategory.preference;
    final contentCtrl = TextEditingController(text: existing?.content ?? '');
    final isEdit = existing != null;

    final ok = await showModalBottomSheet<bool>(
      context: context,
      isScrollControlled: true,
      backgroundColor: Colors.white,
      shape: const RoundedRectangleBorder(
        borderRadius: BorderRadius.vertical(top: Radius.circular(24)),
      ),
      builder: (ctx) => StatefulBuilder(
        builder: (ctx, setSheetState) {
          final bottomInset = MediaQuery.of(ctx).viewInsets.bottom;
          return Padding(
            padding: EdgeInsets.fromLTRB(20, 16, 20, 20 + bottomInset),
            child: Column(
              mainAxisSize: MainAxisSize.min,
              crossAxisAlignment: CrossAxisAlignment.stretch,
              children: [
                Center(
                  child: Container(
                    width: 36,
                    height: 4,
                    decoration: BoxDecoration(
                      color: NemoTheme.border,
                      borderRadius: BorderRadius.circular(999),
                    ),
                  ),
                ),
                const SizedBox(height: 14),
                Text(
                  isEdit ? 'Chỉnh sửa ghi nhớ' : 'Thêm thông tin để Nemo nhớ',
                  style: const TextStyle(
                    fontSize: 17,
                    fontWeight: FontWeight.w800,
                    color: NemoTheme.ink,
                  ),
                ),
                const SizedBox(height: 12),
                Wrap(
                  spacing: 6,
                  runSpacing: 6,
                  children: _catLabels.entries.map((entry) {
                    final selected = cat == entry.key;
                    return ChoiceChip(
                      label: Text(entry.value),
                      selected: selected,
                      onSelected: (_) => setSheetState(() => cat = entry.key),
                    );
                  }).toList(),
                ),
                const SizedBox(height: 12),
                TextField(
                  controller: contentCtrl,
                  autofocus: !isEdit,
                  maxLines: 3,
                  maxLength: 500,
                  decoration: InputDecoration(
                    labelText: 'Nội dung ghi nhớ',
                    hintText: hintText ?? 'VD: Chủ nhân thích uống cà phê đen không đường',
                  ),
                ),
                const SizedBox(height: 12),
                Row(
                  children: [
                    Expanded(
                      child: OutlinedButton(
                        onPressed: () => Navigator.pop(ctx, false),
                        child: const Text('Hủy'),
                      ),
                    ),
                    const SizedBox(width: 10),
                    Expanded(
                      flex: 2,
                      child: FilledButton(
                        onPressed: () => Navigator.pop(ctx, true),
                        child: Text(isEdit ? 'Cập nhật' : 'Lưu & Đồng bộ'),
                      ),
                    ),
                  ],
                ),
              ],
            ),
          );
        },
      ),
    );

    final trimmed = contentCtrl.text.trim();
    contentCtrl.dispose();
    if (ok != true || trimmed.isEmpty) return;

    final ctrl = ref.read(memoryControllerProvider.notifier);
    if (isEdit) {
      await ctrl.update(
        memoryId: existing.id,
        category: cat,
        content: trimmed,
        enabled: existing.enabled,
      );
    } else {
      await ctrl.create(category: cat, content: trimmed);
    }
  }

  Future<void> _confirmRemove(MemoryItem item) async {
    final ok = await showDialog<bool>(
      context: context,
      builder: (ctx) => AlertDialog(
        title: const Text('Xóa ghi nhớ này?'),
        content: Text(
          item.content,
          maxLines: 3,
          overflow: TextOverflow.ellipsis,
        ),
        actions: [
          TextButton(onPressed: () => Navigator.pop(ctx, false), child: const Text('Hủy')),
          FilledButton(
            style: FilledButton.styleFrom(backgroundColor: NemoTheme.danger),
            onPressed: () => Navigator.pop(ctx, true),
            child: const Text('Xóa'),
          ),
        ],
      ),
    );
    if (ok == true) {
      await ref.read(memoryControllerProvider.notifier).remove(item.id);
    }
  }

  @override
  Widget build(BuildContext context) {
    final st = ref.watch(memoryControllerProvider);
    final linked = st.mcpDeviceId != null;
    final filteredItems = _filterCategory == null
        ? st.items
        : st.items.where((m) => m.category == _filterCategory).toList();

    return Scaffold(
      body: Column(
        children: [
          Padding(
            padding: const EdgeInsets.fromLTRB(16, 12, 16, 4),
            child: InkWell(

              borderRadius: BorderRadius.circular(20),
              child: Container(
                padding: const EdgeInsets.all(16),
                decoration: BoxDecoration(
                  color: linked ? NemoTheme.obsidian : NemoTheme.warnBg,
                  borderRadius: BorderRadius.circular(20),
                  border: Border.all(
                    color: linked ? NemoTheme.obsidianBorder : NemoTheme.warnBorder,
                  ),
                ),
                child: Row(
                  children: [
                    CircleAvatar(
                      backgroundColor:
                          linked ? const Color(0x28148449) : const Color(0x22754714),
                      child: Icon(
                        linked ? CupertinoIcons.checkmark_shield_fill : CupertinoIcons.link,
                        size: 20,
                        color: linked ? const Color(0xFF4ADE80) : NemoTheme.warnInk,
                      ),
                    ),
                    const SizedBox(width: 12),
                    Expanded(
                      child: Column(
                        crossAxisAlignment: CrossAxisAlignment.start,
                        children: [
                          Text(
                            'BỘ NHỚ THÔNG MINH',
                            style: NemoTheme.eyebrowStyle(
                              dark: linked,
                              color: linked ? NemoTheme.accentHover : NemoTheme.warnInk,
                            ),
                          ),
                          const SizedBox(height: 3),
                          Text(
                            linked
                                ? 'Đã bật tự động đồng bộ với Deskbot'
                                : 'Đang chờ xác minh liên kết MCP',
                            style: TextStyle(
                              fontWeight: FontWeight.w700,
                              fontSize: 13.5,
                              color: linked ? Colors.white : NemoTheme.warnInk,
                            ),
                          ),
                        ],
                      ),
                    ),
                    IconButton(
                      tooltip: 'Đồng bộ lại',
                      onPressed: !linked || st.syncing
                          ? null
                          : () => ref.read(memoryControllerProvider.notifier).syncNow(),
                      icon: Icon(
                        CupertinoIcons.arrow_2_circlepath,
                        size: 20,
                        color: linked ? NemoTheme.accentHover : NemoTheme.warnInk,
                      ),
                    ),
                  ],
                ),
              ),
            ),
          ),
          if (st.loading || st.syncing) const LinearProgressIndicator(color: NemoTheme.accent),
          if (st.error != null)
            Padding(
              padding: const EdgeInsets.fromLTRB(16, 8, 16, 4),
              child: Text(st.error!, style: const TextStyle(color: NemoTheme.danger)),
            ),
          if (st.items.isNotEmpty)
            SizedBox(
              height: 46,
              child: ListView(
                scrollDirection: Axis.horizontal,
                padding: const EdgeInsets.symmetric(horizontal: 16, vertical: 4),
                children: [
                  Padding(
                    padding: const EdgeInsets.only(right: 6),
                    child: ChoiceChip(
                      label: Text('Tất cả (${st.items.length})'),
                      selected: _filterCategory == null,
                      onSelected: (_) => setState(() => _filterCategory = null),
                    ),
                  ),
                  ..._catLabels.entries.map((entry) {
                    final count = st.items.where((m) => m.category == entry.key).length;
                    if (count == 0) return const SizedBox.shrink();
                    return Padding(
                      padding: const EdgeInsets.only(right: 6),
                      child: ChoiceChip(
                        label: Text('${entry.value} ($count)'),
                        selected: _filterCategory == entry.key,
                        onSelected: (_) => setState(() => _filterCategory = entry.key),
                      ),
                    );
                  }),
                ],
              ),
            ),
          Expanded(
            child: st.items.isEmpty
                ? Center(
                    child: SingleChildScrollView(
                      padding: const EdgeInsets.all(24),
                      child: Column(
                        mainAxisSize: MainAxisSize.min,
                        children: [
                          const Text(
                            'Chưa có ghi nhớ nào.\nChọn nhanh một gợi ý bên dưới để dạy Deskbot:',
                            textAlign: TextAlign.center,
                            style: TextStyle(color: NemoTheme.inkMuted, height: 1.45),
                          ),
                          const SizedBox(height: 16),
                          Wrap(
                            spacing: 8,
                            runSpacing: 8,
                            alignment: WrapAlignment.center,
                            children: _quickTemplates.map((tpl) {
                              return ActionChip(
                                avatar: const Icon(
                                  CupertinoIcons.plus_circle_fill,
                                  size: 16,
                                  color: NemoTheme.accent,
                                ),
                                label: Text(tpl.label),
                                onPressed: () => _openMemorySheet(
                                  initialCategory: tpl.category,
                                  hintText: tpl.hint,
                                ),
                              );
                            }).toList(),
                          ),
                        ],
                      ),
                    ),
                  )
                : RefreshIndicator(
                    onRefresh: () => ref.read(memoryControllerProvider.notifier).load(),
                    child: ListView.separated(
                      padding: const EdgeInsets.fromLTRB(16, 8, 16, 88),
                      itemCount: filteredItems.length,
                      separatorBuilder: (_, __) => const SizedBox(height: 8),
                      itemBuilder: (_, idx) {
                        final item = filteredItems[idx];
                        return Card(
                          child: InkWell(
                            borderRadius: BorderRadius.circular(20),
                            onTap: () => _openMemorySheet(existing: item),
                            child: Padding(
                              padding: const EdgeInsets.fromLTRB(16, 12, 8, 12),
                              child: Row(
                                crossAxisAlignment: CrossAxisAlignment.center,
                                children: [
                                  Expanded(
                                    child: Column(
                                      crossAxisAlignment: CrossAxisAlignment.start,
                                      children: [
                                        Text(
                                          item.content,
                                          style: TextStyle(
                                            fontWeight: FontWeight.w600,
                                            fontSize: 14,
                                            color: item.enabled ? NemoTheme.ink : NemoTheme.inkMuted,
                                            decoration: item.enabled
                                                ? null
                                                : TextDecoration.lineThrough,
                                          ),
                                        ),
                                        const SizedBox(height: 8),
                                        Row(
                                          children: [
                                            Container(
                                              padding: const EdgeInsets.symmetric(
                                                horizontal: 8,
                                                vertical: 2,
                                              ),
                                              decoration: BoxDecoration(
                                                color: NemoTheme.surfaceSoft,
                                                borderRadius: BorderRadius.circular(999),
                                                border: Border.all(color: NemoTheme.border),
                                              ),
                                              child: Text(
                                                _catLabels[item.category] ?? item.category.name,
                                                style: const TextStyle(
                                                  color: NemoTheme.ink,
                                                  fontSize: 10.5,
                                                  fontWeight: FontWeight.w600,
                                                ),
                                              ),
                                            ),
                                            const SizedBox(width: 8),
                                            _SyncBadge(status: item.syncStatus),
                                          ],
                                        ),
                                      ],
                                    ),
                                  ),
                                  Switch.adaptive(
                                    value: item.enabled,
                                    activeTrackColor: NemoTheme.accent,
                                    onChanged: st.syncing
                                        ? null
                                        : (v) => ref.read(memoryControllerProvider.notifier).update(
                                              memoryId: item.id,
                                              category: item.category,
                                              content: item.content,
                                              enabled: v,
                                            ),
                                  ),
                                  IconButton(
                                    icon: const Icon(
                                      CupertinoIcons.trash,
                                      size: 19,
                                      color: NemoTheme.danger,
                                    ),
                                    onPressed: () => _confirmRemove(item),
                                  ),
                                ],
                              ),
                            ),
                          ),
                        );
                      },
                    ),
                  ),
          ),
        ],
      ),
      floatingActionButton: FloatingActionButton.extended(
        backgroundColor: NemoTheme.accent,
        foregroundColor: NemoTheme.accentInk,
        onPressed: () => _openMemorySheet(),
        icon: const Icon(CupertinoIcons.lightbulb_fill, size: 19),
        label: const Text('Thêm ghi nhớ', style: TextStyle(fontWeight: FontWeight.w700)),
      ),
    );
  }
}

class _SyncBadge extends StatelessWidget {
  const _SyncBadge({required this.status});

  final MemorySyncStatus status;

  @override
  Widget build(BuildContext context) {
    final (label, fg, bg) = switch (status) {
      MemorySyncStatus.synced => ('Đã đồng bộ', NemoTheme.good, NemoTheme.goodSoft),
      MemorySyncStatus.failed => ('Lỗi đồng bộ', NemoTheme.danger, NemoTheme.dangerSoft),
      MemorySyncStatus.pendingLink => ('Chờ kích hoạt', NemoTheme.warnInk, NemoTheme.warnBg),
      MemorySyncStatus.pending => ('Đang đồng bộ...', NemoTheme.accentDeep, NemoTheme.accentSoft),
    };
    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 2),
      decoration: BoxDecoration(color: bg, borderRadius: BorderRadius.circular(999)),
      child: Text(label, style: TextStyle(color: fg, fontSize: 10.5, fontWeight: FontWeight.w700)),
    );
  }
}
