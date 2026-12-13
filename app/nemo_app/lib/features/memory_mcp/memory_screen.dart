import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/models/nemo_models.dart';
import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';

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

  @override
  void initState() {
    super.initState();
    Future.microtask(() => ref.read(memoryControllerProvider.notifier).load());
  }

  Future<void> _openAddMemoryDialog() async {
    MemoryCategory cat = MemoryCategory.preference;
    final contentCtrl = TextEditingController();

    final ok = await showDialog<bool>(
      context: context,
      builder: (ctx) => StatefulBuilder(
        builder: (ctx, setDlgState) => AlertDialog(
          title: const Text('Thêm thông tin để Nemo nhớ'),
          content: Column(
            mainAxisSize: MainAxisSize.min,
            children: [
              DropdownButtonFormField<MemoryCategory>(
                initialValue: cat,
                decoration: const InputDecoration(labelText: 'Danh mục'),
                items: _catLabels.entries
                    .map((e) => DropdownMenuItem(value: e.key, child: Text(e.value)))
                    .toList(),
                onChanged: (v) {
                  if (v != null) setDlgState(() => cat = v);
                },
              ),
              const SizedBox(height: 12),
              TextField(
                controller: contentCtrl,
                maxLines: 3,
                decoration: const InputDecoration(
                  labelText: 'Nội dung ghi nhớ',
                  hintText: 'VD: Chủ nhân thích uống cà phê đen không đường',
                ),
              ),
            ],
          ),
          actions: [
            TextButton(onPressed: () => Navigator.pop(ctx, false), child: const Text('Hủy')),
            FilledButton(onPressed: () => Navigator.pop(ctx, true), child: const Text('Lưu & Đồng bộ MCP')),
          ],
        ),
      ),
    );

    if (ok == true && contentCtrl.text.trim().isNotEmpty) {
      await ref
          .read(memoryControllerProvider.notifier)
          .create(category: cat, content: contentCtrl.text);
    }
    contentCtrl.dispose();
  }

  Future<void> _openLinkMcpDialog(String? currentId) async {
    final ctrl = TextEditingController(text: currentId ?? '');
    final ok = await showDialog<bool>(
      context: context,
      builder: (ctx) => AlertDialog(
        title: const Text('Liên kết https://mcp.chotdiy.store'),
        content: TextField(
          controller: ctrl,
          decoration: const InputDecoration(
            labelText: 'MCP Device ID trên mcp.chotdiy.store',
            hintText: 'VD: dev_a1b2c3d4',
          ),
        ),
        actions: [
          TextButton(onPressed: () => Navigator.pop(ctx, false), child: const Text('Hủy')),
          FilledButton(onPressed: () => Navigator.pop(ctx, true), child: const Text('Liên kết')),
        ],
      ),
    );
    if (ok == true && ctrl.text.trim().isNotEmpty) {
      await ref.read(memoryControllerProvider.notifier).linkMcpDevice(ctrl.text);
    }
    ctrl.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final st = ref.watch(memoryControllerProvider);
    final linked = st.mcpDeviceId != null;

    return Scaffold(
      body: Column(
        children: [
          Padding(
            padding: const EdgeInsets.fromLTRB(16, 12, 16, 4),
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
                    backgroundColor: linked ? const Color(0x28148449) : const Color(0x22754714),
                    child: Icon(
                      linked ? CupertinoIcons.cloud_upload_fill : CupertinoIcons.link,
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
                          'MCP HUB · CHOTDIY.STORE',
                          style: NemoTheme.eyebrowStyle(
                            dark: linked,
                            color: linked ? NemoTheme.accentHover : NemoTheme.warnInk,
                          ),
                        ),
                        const SizedBox(height: 3),
                        Text(
                          linked
                              ? 'Đã liên kết: ${st.mcpDeviceId}'
                              : 'Chưa liên kết ID trên mcp.chotdiy.store',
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
                    tooltip: 'Liên kết MCP ID',
                    onPressed: () => _openLinkMcpDialog(st.mcpDeviceId),
                    icon: Icon(CupertinoIcons.pencil, size: 20, color: linked ? Colors.white : NemoTheme.warnInk),
                  ),
                  IconButton(
                    tooltip: 'Đồng bộ lại',
                    onPressed: st.syncing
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
          if (st.loading || st.syncing) const LinearProgressIndicator(color: NemoTheme.accent),
          if (st.error != null)
            Padding(
              padding: const EdgeInsets.all(12),
              child: Text(st.error!, style: const TextStyle(color: NemoTheme.danger)),
            ),
          Expanded(
            child: st.items.isEmpty
                ? const Center(
                    child: Padding(
                      padding: EdgeInsets.all(24),
                      child: Text(
                        'Chưa có ghi nhớ nào.\nThêm thông tin cá nhân để tự động đồng bộ vào kho công cụ MCP.',
                        textAlign: TextAlign.center,
                        style: TextStyle(color: NemoTheme.inkMuted),
                      ),
                    ),
                  )
                : ListView.separated(
                    padding: const EdgeInsets.fromLTRB(16, 8, 16, 84),
                    itemCount: st.items.length,
                    separatorBuilder: (_, __) => const SizedBox(height: 8),
                    itemBuilder: (_, idx) {
                      final item = st.items[idx];
                      return Card(
                        child: ListTile(
                          title: Text(
                            item.content,
                            style: const TextStyle(fontWeight: FontWeight.w600, color: NemoTheme.ink),
                          ),
                          subtitle: Padding(
                            padding: const EdgeInsets.only(top: 6),
                            child: Row(
                              children: [
                                Container(
                                  padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 2),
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
                          ),
                          trailing: IconButton(
                            icon: const Icon(CupertinoIcons.trash, size: 19, color: NemoTheme.danger),
                            onPressed: () =>
                                ref.read(memoryControllerProvider.notifier).remove(item.id),
                          ),
                        ),
                      );
                    },
                  ),
          ),
        ],
      ),
      floatingActionButton: FloatingActionButton.extended(
        backgroundColor: NemoTheme.accent,
        foregroundColor: NemoTheme.accentInk,
        onPressed: _openAddMemoryDialog,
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
      MemorySyncStatus.synced => ('Đã đồng bộ MCP', NemoTheme.good, NemoTheme.goodSoft),
      MemorySyncStatus.failed => ('Lỗi đồng bộ', NemoTheme.danger, NemoTheme.dangerSoft),
      MemorySyncStatus.pendingLink => ('Chờ liên kết MCP', NemoTheme.warnInk, NemoTheme.warnBg),
      MemorySyncStatus.pending => ('Đang đồng bộ...', NemoTheme.accentDeep, NemoTheme.accentSoft),
    };
    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 2),
      decoration: BoxDecoration(color: bg, borderRadius: BorderRadius.circular(999)),
      child: Text(label, style: TextStyle(color: fg, fontSize: 10.5, fontWeight: FontWeight.w700)),
    );
  }
}
