import 'package:flutter/cupertino.dart';
import 'package:flutter/foundation.dart';
import 'package:flutter/services.dart';
import 'package:intl/intl.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/models/nemo_models.dart';
import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';
import 'schedule_controller.dart';

class ScheduleScreen extends ConsumerStatefulWidget {
  const ScheduleScreen({super.key});

  @override
  ConsumerState<ScheduleScreen> createState() => _ScheduleScreenState();
}

class _ScheduleScreenState extends ConsumerState<ScheduleScreen> {
  static const Map<ScheduleKind, String> _kindLabels = {
    ScheduleKind.timer: 'Hẹn giờ',
    ScheduleKind.alarm: 'Báo thức',
    ScheduleKind.reminder: 'Nhắc nhở',
    ScheduleKind.dailyPlan: 'Lịch trình',
    ScheduleKind.timetable: 'Thời khóa biểu',
    ScheduleKind.event: 'Sự kiện',
  };

  int _focusMinutes = 25;
  bool _importing = false;

  Future<void> _syncCalendar(bool reminders) async {
    final deviceId = ref.read(deviceControllerProvider).activeDeviceId;
    if (_importing || deviceId == null) return;
    setState(() => _importing = true);
    try {
      const channel = MethodChannel('store.chotdiy.nemo/phone_bridge');
      final raw = await channel
          .invokeListMethod<dynamic>('readCalendar', {'reminders': reminders});
      if (!mounted ||
          ref.read(deviceControllerProvider).activeDeviceId != deviceId) return;
      final rows = (raw ?? const [])
          .whereType<Map>()
          .map((item) => Map<String, dynamic>.from(item))
          .where((item) =>
              item['id'] is String &&
              item['start_ms'] is int &&
              (item['title'] as String? ?? '').trim().isNotEmpty)
          .map((item) => {
                ...item,
                'source_kind': reminders ? 'apple_reminder' : 'calendar'
              })
          .toList()
        ..sort(
            (a, b) => (a['start_ms'] as int).compareTo(b['start_ms'] as int));
      if (rows.isEmpty) {
        ScaffoldMessenger.of(context).showSnackBar(
            const SnackBar(content: Text('Không có mục nào trong 7 ngày tới')));
        return;
      }
      final selected = <int>{};
      final confirmed = await showDialog<bool>(
          context: context,
          builder: (dialog) => StatefulBuilder(
              builder: (dialog, update) => AlertDialog(
                    title: Text(
                        reminders ? 'Lời nhắc Apple' : 'Lịch trên điện thoại'),
                    content: SizedBox(
                        width: 360,
                        height: 340,
                        child: Column(children: [
                          const Text(
                              'Chọn tối đa 20 mục để gửi tiêu đề và thời gian đến Nemo Cloud và Deskbot.'),
                          Expanded(
                              child: ListView.builder(
                                  itemCount: rows.length,
                                  itemBuilder: (_, index) {
                                    final item = rows[index];
                                    final date =
                                        DateTime.fromMillisecondsSinceEpoch(
                                            item['start_ms'] as int);
                                    return CheckboxListTile(
                                        contentPadding: EdgeInsets.zero,
                                        value: selected.contains(index),
                                        onChanged: (value) => update(() {
                                              if (value == true &&
                                                  selected.length < 20)
                                                selected.add(index);
                                              if (value == false)
                                                selected.remove(index);
                                            }),
                                        title: Text(item['title'] as String),
                                        subtitle: Text(
                                            '${DateFormat('dd/MM HH:mm').format(date)} · ${item['calendar'] ?? ''}'));
                                  })),
                        ])),
                    actions: [
                      TextButton(
                          onPressed: () => Navigator.pop(dialog, false),
                          child: const Text('Hủy')),
                      FilledButton(
                          onPressed: selected.isEmpty
                              ? null
                              : () => Navigator.pop(dialog, true),
                          child: Text('Đồng bộ (${selected.length})'))
                    ],
                  )));
      if (confirmed != true ||
          !mounted ||
          ref.read(deviceControllerProvider).activeDeviceId != deviceId) return;
      final ok = await ref
          .read(scheduleControllerProvider.notifier)
          .importCalendar(selected.map((index) => rows[index]).toList());
      if (mounted)
        ScaffoldMessenger.of(context).showSnackBar(SnackBar(
            content: Text(ok
                ? 'Đã đồng bộ lịch lên Deskbot'
                : 'Kiểm tra lịch đã lưu và kết nối thẻ SD. Có thể đồng bộ lại.')));
    } on PlatformException catch (error) {
      if (mounted)
        ScaffoldMessenger.of(context).showSnackBar(SnackBar(
            content: Text(error.code == 'PERMISSION'
                ? 'Hãy cấp quyền đọc lịch trong Cài đặt.'
                : 'Không đọc được lịch trên điện thoại.')));
    } catch (_) {
      if (mounted)
        ScaffoldMessenger.of(context).showSnackBar(
            const SnackBar(content: Text('Chưa đồng bộ được lịch')));
    } finally {
      if (mounted) setState(() => _importing = false);
    }
  }

  @override
  void initState() {
    super.initState();
    Future.microtask(() {
      if (!mounted) return;
      final ctrl = ref.read(scheduleControllerProvider.notifier);
      ctrl.ensureLoaded();
      ctrl.ensureSoundsLoaded();
    });
  }

  Future<void> _startQuickTimer(int minutes) async {
    setState(() => _focusMinutes = minutes);
    await ref.read(scheduleControllerProvider.notifier).create(
      kind: ScheduleKind.timer,
      title: 'Tập trung $minutes phút',
      payload: {'timer_min': minutes},
    );
  }

  Future<void> _openCreateDialog() async {
    final st0 = ref.read(scheduleControllerProvider);
    ScheduleKind kind = ScheduleKind.alarm;
    final titleCtrl = TextEditingController();
    final minCtrl = TextEditingController(text: '25');
    final dateCtrl = TextEditingController(
        text: DateFormat('yyyy-MM-dd').format(DateTime.now()));
    TimeOfDay time = const TimeOfDay(hour: 7, minute: 0);
    int weekday = 1;
    String selectedSound = st0.soundConfig.alarmSound;
    double selectedVol = st0.soundConfig.alarmVolumePct.toDouble();

    final created = await showDialog<bool>(
      context: context,
      builder: (ctx) => StatefulBuilder(
        builder: (ctx, setDlgState) => AlertDialog(
          title: const Text('Thêm lịch mới'),
          content: SingleChildScrollView(
            child: Column(
              mainAxisSize: MainAxisSize.min,
              children: [
                DropdownButtonFormField<ScheduleKind>(
                  initialValue: kind,
                  isExpanded: true,
                  decoration: const InputDecoration(labelText: 'Loại'),
                  selectedItemBuilder: (context) => _kindLabels.entries
                      .map((e) => Align(
                            alignment: AlignmentDirectional.centerStart,
                            child: Text(
                              e.value,
                              maxLines: 1,
                              overflow: TextOverflow.ellipsis,
                            ),
                          ))
                      .toList(),
                  items: _kindLabels.entries
                      .map((e) =>
                          DropdownMenuItem(value: e.key, child: Text(e.value)))
                      .toList(),
                  onChanged: (v) {
                    if (v != null) {
                      setDlgState(() {
                        kind = v;
                        final isAlarm = v == ScheduleKind.alarm;
                        selectedSound = isAlarm
                            ? st0.soundConfig.alarmSound
                            : st0.soundConfig.notifySound;
                        selectedVol = (isAlarm
                                ? st0.soundConfig.alarmVolumePct
                                : st0.soundConfig.notifyVolumePct)
                            .toDouble();
                      });
                    }
                  },
                ),
                const SizedBox(height: 12),
                TextField(
                  controller: titleCtrl,
                  decoration: const InputDecoration(
                    labelText: 'Tiêu đề',
                    hintText: 'VD: Thức dậy / Tiết 1 Toán / Họp nhóm',
                  ),
                ),
                const SizedBox(height: 12),
                if (kind == ScheduleKind.timer)
                  TextField(
                    controller: minCtrl,
                    keyboardType: TextInputType.number,
                    decoration:
                        const InputDecoration(labelText: 'Số phút đếm ngược'),
                  )
                else ...[
                  ListTile(
                    contentPadding: EdgeInsets.zero,
                    title: const Text('Giờ thực hiện'),
                    trailing: TextButton(
                      onPressed: () async {
                        final picked = await showTimePicker(
                            context: ctx, initialTime: time);
                        if (picked != null) setDlgState(() => time = picked);
                      },
                      child: Text(
                        '${time.hour.toString().padLeft(2, '0')}:${time.minute.toString().padLeft(2, '0')}',
                        style: NemoTheme.monoStyle(
                            size: 16, weight: FontWeight.w700),
                      ),
                    ),
                  ),
                  if (kind == ScheduleKind.timetable)
                    DropdownButtonFormField<int>(
                      initialValue: weekday,
                      decoration: const InputDecoration(labelText: 'Thứ'),
                      items: const [
                        DropdownMenuItem(value: 1, child: Text('Thứ 2')),
                        DropdownMenuItem(value: 2, child: Text('Thứ 3')),
                        DropdownMenuItem(value: 3, child: Text('Thứ 4')),
                        DropdownMenuItem(value: 4, child: Text('Thứ 5')),
                        DropdownMenuItem(value: 5, child: Text('Thứ 6')),
                        DropdownMenuItem(value: 6, child: Text('Thứ 7')),
                        DropdownMenuItem(value: 0, child: Text('Chủ nhật')),
                      ],
                      onChanged: (v) {
                        if (v != null) setDlgState(() => weekday = v);
                      },
                    ),
                  if (kind == ScheduleKind.event) ...[
                    const SizedBox(height: 10),
                    TextField(
                      controller: dateCtrl,
                      decoration:
                          const InputDecoration(labelText: 'Ngày (YYYY-MM-DD)'),
                    ),
                  ],
                ],
                if (kind == ScheduleKind.alarm ||
                    kind == ScheduleKind.reminder ||
                    kind == ScheduleKind.timer) ...[
                  const SizedBox(height: 12),
                  DropdownButtonFormField<String>(
                    initialValue: (kind == ScheduleKind.alarm
                                ? st0.alarmSounds
                                : st0.notifySounds)
                            .contains(selectedSound)
                        ? selectedSound
                        : (kind == ScheduleKind.alarm
                            ? st0.alarmSounds.first
                            : st0.notifySounds.first),
                    isExpanded: true,
                    decoration: const InputDecoration(labelText: 'Nhạc chuông'),
                    selectedItemBuilder: (context) => (kind == ScheduleKind.alarm
                            ? st0.alarmSounds
                            : st0.notifySounds)
                        .map((s) => Align(
                              alignment: AlignmentDirectional.centerStart,
                              child: Text(
                                AlarmSoundConfig.formatSoundLabel(s),
                                maxLines: 1,
                                overflow: TextOverflow.ellipsis,
                              ),
                            ))
                        .toList(),
                    items: (kind == ScheduleKind.alarm
                            ? st0.alarmSounds
                            : st0.notifySounds)
                        .map((s) => DropdownMenuItem(
                              value: s,
                              child: Text(
                                AlarmSoundConfig.formatSoundLabel(s),
                                overflow: TextOverflow.ellipsis,
                              ),
                            ))
                        .toList(),
                    onChanged: (v) {
                      if (v != null) setDlgState(() => selectedSound = v);
                    },
                  ),
                  const SizedBox(height: 8),
                  Row(
                    mainAxisAlignment: MainAxisAlignment.spaceBetween,
                    children: [
                      const Text('Âm lượng',
                          style: TextStyle(fontWeight: FontWeight.w600)),
                      Text('${selectedVol.round()}%',
                          style:
                              NemoTheme.monoStyle(color: NemoTheme.accentDeep)),
                    ],
                  ),
                  Slider(
                    value: selectedVol,
                    min: 10,
                    max: 100,
                    divisions: 18,
                    onChanged: (v) => setDlgState(() => selectedVol = v),
                  ),
                ],
              ],
            ),
          ),
          actions: [
            TextButton(
                onPressed: () => Navigator.pop(ctx, false),
                child: const Text('Hủy')),
            FilledButton(
              onPressed: () => Navigator.pop(ctx, true),
              child: const Text('Lưu & Đồng bộ'),
            ),
          ],
        ),
      ),
    );

    if (created == true && titleCtrl.text.trim().isNotEmpty) {
      final payload = <String, dynamic>{};
      if (kind == ScheduleKind.timer) {
        payload['timer_min'] = int.tryParse(minCtrl.text.trim()) ?? 15;
        payload['sound'] = selectedSound;
        payload['volume_pct'] = selectedVol.round();
      } else {
        payload['hour'] = time.hour;
        payload['minute'] = time.minute;
        payload['days_mask'] = 127;
        if (kind == ScheduleKind.alarm || kind == ScheduleKind.reminder) {
          payload['sound'] = selectedSound;
          payload['volume_pct'] = selectedVol.round();
        }
        if (kind == ScheduleKind.timetable) payload['weekday'] = weekday;
        if (kind == ScheduleKind.event) payload['date'] = dateCtrl.text.trim();
      }
      await ref.read(scheduleControllerProvider.notifier).create(
            kind: kind,
            title: titleCtrl.text,
            payload: payload,
          );
    }
    titleCtrl.dispose();
    minCtrl.dispose();
    dateCtrl.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final st = ref.watch(scheduleControllerProvider);
    final wsConnected =
        ref.watch(deviceControllerProvider.select((s) => s.ready));
    ref.listen<bool>(
      deviceControllerProvider.select((s) => s.ready),
      (prev, next) {
        if (next && !st.soundLoaded) {
          ref.read(scheduleControllerProvider.notifier).ensureSoundsLoaded();
        }
      },
    );
    final colors = context.nemoColors;
    final items = st.visibleItems;

    return Scaffold(
      body: RefreshIndicator(
        onRefresh: () async {
          final ctrl = ref.read(scheduleControllerProvider.notifier);
          await ctrl.load();
          await ctrl.loadSounds();
        },
        child: CustomScrollView(
          physics: const AlwaysScrollableScrollPhysics(),
          slivers: [
            SliverToBoxAdapter(
              child: Padding(
                padding: const EdgeInsets.fromLTRB(16, 12, 16, 8),
                child: Container(
                  padding: const EdgeInsets.all(18),
                  decoration: BoxDecoration(
                    color: NemoTheme.obsidian,
                    borderRadius: BorderRadius.circular(24),
                  ),
                  child: Column(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    children: [
                      Text(
                        'TẬP TRUNG',
                        style: NemoTheme.eyebrowStyle(
                            dark: true, color: NemoTheme.accentHover),
                      ),
                      const SizedBox(height: 12),
                      Row(
                        children: [
                          SizedBox(
                            width: 78,
                            height: 78,
                            child: Stack(
                              alignment: Alignment.center,
                              children: [
                                SizedBox(
                                  width: 78,
                                  height: 78,
                                  child: CircularProgressIndicator(
                                    value: _focusMinutes / 60.0,
                                    strokeWidth: 6,
                                    backgroundColor: const Color(0xFF35353C),
                                    valueColor:
                                        const AlwaysStoppedAnimation<Color>(
                                            NemoTheme.accentHover),
                                  ),
                                ),
                                Text(
                                  '${_focusMinutes}p',
                                  style: NemoTheme.monoStyle(
                                    size: 17,
                                    color: Colors.white,
                                    weight: FontWeight.w700,
                                  ),
                                ),
                              ],
                            ),
                          ),
                          const SizedBox(width: 14),
                          Expanded(
                            child: Column(
                              crossAxisAlignment: CrossAxisAlignment.start,
                              children: [
                                const Text(
                                  'Hẹn giờ tập trung nhanh',
                                  style: TextStyle(
                                      color: Colors.white,
                                      fontWeight: FontWeight.w700,
                                      fontSize: 15),
                                ),
                                const SizedBox(height: 8),
                                Wrap(
                                  spacing: 6,
                                  runSpacing: 6,
                                  children: [5, 15, 25, 45].map((m) {
                                    final selected = _focusMinutes == m;
                                    return ChoiceChip(
                                      label: Text('${m}p'),
                                      selected: selected,
                                      selectedColor: NemoTheme.accent,
                                      backgroundColor: const Color(0xFF1F222A),
                                      side: BorderSide(
                                        color: selected
                                            ? NemoTheme.accent
                                            : const Color(0xFF3F4452),
                                      ),
                                      labelStyle: TextStyle(
                                        fontFamily: 'monospace',
                                        fontSize: 11,
                                        fontWeight: FontWeight.w700,
                                        color: selected
                                            ? NemoTheme.accentInk
                                            : Colors.white,
                                      ),
                                      onSelected: (_) =>
                                          setState(() => _focusMinutes = m),
                                    );
                                  }).toList(),
                                ),
                              ],
                            ),
                          ),
                        ],
                      ),
                      const SizedBox(height: 12),
                      if (MediaQuery.textScalerOf(context).scale(14) > 20)
                        Column(
                          crossAxisAlignment: CrossAxisAlignment.stretch,
                          children: [
                            OutlinedButton(
                              style: studioDarkCardButtonStyle(primary: true),
                              onPressed: () => _startQuickTimer(_focusMinutes),
                              child: const Text('Bắt đầu', maxLines: 1),
                            ),
                            const SizedBox(height: 8),
                            OutlinedButton(
                              style: studioDarkCardButtonStyle(),
                              onPressed: wsConnected
                                  ? () => ref
                                      .read(deviceControllerProvider.notifier)
                                      .sendRpc('alarm',
                                          params: {'action': 'dismiss'})
                                  : null,
                              child: const Text('Tắt chuông'),
                            ),
                          ],
                        )
                      else
                        Row(
                          children: [
                            Expanded(
                              child: OutlinedButton(
                                style: studioDarkCardButtonStyle(primary: true),
                                onPressed: () => _startQuickTimer(_focusMinutes),
                                child: const Text('Bắt đầu', maxLines: 1),
                              ),
                            ),
                            const SizedBox(width: 8),
                            OutlinedButton(
                              style: studioDarkCardButtonStyle(),
                              onPressed: wsConnected
                                  ? () => ref
                                      .read(deviceControllerProvider.notifier)
                                      .sendRpc('alarm',
                                          params: {'action': 'dismiss'})
                                  : null,
                              child: const Text('Tắt chuông'),
                            ),
                          ],
                        ),
                    ],
                  ),
                ),
              ),
            ),
            SliverToBoxAdapter(
              child: Padding(
                padding: const EdgeInsets.fromLTRB(16, 4, 16, 4),
                child: Card(
                  child: ExpansionTile(
                    tilePadding: const EdgeInsets.symmetric(horizontal: 16),
                    childrenPadding: const EdgeInsets.fromLTRB(16, 12, 16, 16),
                    shape: const Border(),
                    collapsedShape: const Border(),
                    leading: Icon(CupertinoIcons.music_note_2,
                        color: colors.accentText, size: 20),
                    title: Text(
                      'Nhạc chuông & Âm lượng',
                      style: TextStyle(
                          fontWeight: FontWeight.w700,
                          fontSize: 14,
                          color: colors.textPrimary),
                    ),
                    subtitle: Text(
                      'Báo thức ${st.soundConfig.alarmVolumePct}% · Thông báo ${st.soundConfig.notifyVolumePct}%',
                      style: TextStyle(
                          fontSize: 12, color: colors.textSecondary),
                    ),
                    children: [
                      _SoundSettingRow(
                        label: 'Chuông báo thức',
                        value: st.soundConfig.alarmSound,
                        options: st.alarmSounds,
                        volumePct: st.soundConfig.alarmVolumePct,
                        enabled: wsConnected && !st.savingSound,
                        onChanged: (v) async {
                          final ok = await ref
                              .read(scheduleControllerProvider.notifier)
                              .saveSoundConfig(
                                  st.soundConfig.copyWith(alarmSound: v));
                          if (mounted && !ok) {
                            ScaffoldMessenger.of(context).showSnackBar(
                              const SnackBar(
                                  content:
                                      Text('Chưa lưu được chuông báo thức')),
                            );
                          }
                        },
                        onVolumeChanged: (vol) => ref
                            .read(scheduleControllerProvider.notifier)
                            .saveSoundConfig(
                                st.soundConfig.copyWith(alarmVolumePct: vol)),
                        onPreview: () => ref
                            .read(scheduleControllerProvider.notifier)
                            .previewSound(st.soundConfig.alarmSound,
                                st.soundConfig.alarmVolumePct),
                      ),
                      const SizedBox(height: 16),
                      _SoundSettingRow(
                        label: 'Chuông thông báo & nhắc nhở',
                        value: st.soundConfig.notifySound,
                        options: st.notifySounds,
                        volumePct: st.soundConfig.notifyVolumePct,
                        enabled: wsConnected && !st.savingSound,
                        onChanged: (v) async {
                          final ok = await ref
                              .read(scheduleControllerProvider.notifier)
                              .saveSoundConfig(
                                  st.soundConfig.copyWith(notifySound: v));
                          if (mounted && !ok) {
                            ScaffoldMessenger.of(context).showSnackBar(
                              const SnackBar(
                                  content:
                                      Text('Chưa lưu được chuông thông báo')),
                            );
                          }
                        },
                        onVolumeChanged: (vol) => ref
                            .read(scheduleControllerProvider.notifier)
                            .saveSoundConfig(
                                st.soundConfig.copyWith(notifyVolumePct: vol)),
                        onPreview: () => ref
                            .read(scheduleControllerProvider.notifier)
                            .previewSound(st.soundConfig.notifySound,
                                st.soundConfig.notifyVolumePct),
                      ),
                    ],
                  ),
                ),
              ),
            ),
            if (!kIsWeb &&
                (defaultTargetPlatform == TargetPlatform.iOS ||
                    defaultTargetPlatform == TargetPlatform.android))
              SliverToBoxAdapter(
                child: Padding(
                  padding:
                      const EdgeInsets.symmetric(horizontal: 16, vertical: 4),
                  child: Row(
                    children: [
                      Expanded(
                        child: OutlinedButton.icon(
                          onPressed: _importing || st.syncing
                              ? null
                              : () => _syncCalendar(false),
                          icon: const Icon(CupertinoIcons.calendar),
                          label: Text(
                              defaultTargetPlatform == TargetPlatform.iOS
                                  ? 'Lịch Apple / Google'
                                  : 'Lịch Google'),
                        ),
                      ),
                      if (defaultTargetPlatform == TargetPlatform.iOS) ...[
                        const SizedBox(width: 8),
                        Expanded(
                          child: OutlinedButton.icon(
                            onPressed: _importing || st.syncing
                                ? null
                                : () => _syncCalendar(true),
                            icon: const Icon(CupertinoIcons.checkmark_circle),
                            label: const Text('Lời nhắc Apple'),
                          ),
                        ),
                      ],
                    ],
                  ),
                ),
              ),
            SliverToBoxAdapter(
              child: SingleChildScrollView(
                scrollDirection: Axis.horizontal,
                padding:
                    const EdgeInsets.symmetric(horizontal: 16, vertical: 6),
                child: Container(
                  padding: const EdgeInsets.all(4),
                  decoration: BoxDecoration(
                    color: colors.surface,
                    borderRadius: BorderRadius.circular(14),
                    border: Border.all(color: colors.border),
                  ),
                  child: Row(
                    children: [
                      _KindTabPill(
                        label: 'Tất cả',
                        selected: st.filterKind == null,
                        onTap: () => ref
                            .read(scheduleControllerProvider.notifier)
                            .setFilter(null),
                      ),
                      ..._kindLabels.entries.map(
                        (e) => _KindTabPill(
                          label: e.value,
                          selected: st.filterKind == e.key,
                          onTap: () => ref
                              .read(scheduleControllerProvider.notifier)
                              .setFilter(e.key),
                        ),
                      ),
                    ],
                  ),
                ),
              ),
            ),
            if (st.loading || st.syncing)
              const SliverToBoxAdapter(
                child: LinearProgressIndicator(color: NemoTheme.accent),
              ),
            if (st.error != null)
              SliverToBoxAdapter(
                child: Padding(
                  padding: const EdgeInsets.all(12),
                  child: Text(st.error!,
                      style: TextStyle(color: colors.danger)),
                ),
              ),
            SliverToBoxAdapter(
              child: Padding(
                padding: const EdgeInsets.fromLTRB(16, 10, 16, 4),
                child: _ScheduleListHeader(
                  count: items.length,
                  onAdd: _openCreateDialog,
                ),
              ),
            ),
            if (items.isEmpty)
              SliverToBoxAdapter(
                child: Padding(
                  padding: const EdgeInsets.fromLTRB(24, 48, 24, 24),
                  child: Text(
                    'Chưa có lịch nào. Nhấn "Thêm lịch" để tạo báo thức, nhắc nhở hoặc thời khóa biểu.',
                    textAlign: TextAlign.center,
                    style: TextStyle(color: colors.textSecondary),
                  ),
                ),
              )
            else
              SliverPadding(
                padding: const EdgeInsets.fromLTRB(16, 8, 16, 0),
                sliver: SliverList.separated(
                  itemCount: items.length,
                  separatorBuilder: (_, __) => const SizedBox(height: 8),
                  itemBuilder: (_, idx) {
                    final item = items[idx];
                    final label =
                        item.payload['source_kind'] == 'apple_reminder'
                            ? 'Lời nhắc'
                            : _kindLabels[item.kind] ?? item.kindWireName;
                    final start = item.payload['start_ms'];
                    final timeStr = start is int
                        ? DateFormat(item.payload['all_day'] == true
                                ? 'dd/MM'
                                : 'dd/MM HH:mm')
                            .format(
                                DateTime.fromMillisecondsSinceEpoch(start))
                        : item.kind == ScheduleKind.timer
                            ? '${item.payload['timer_min'] ?? 0} phút'
                            : '${(item.payload['hour'] ?? 7).toString().padLeft(2, '0')}:${(item.payload['minute'] ?? 0).toString().padLeft(2, '0')}';
                    return Card(
                      child: ListTile(
                        title: Text(
                          item.title,
                          style: TextStyle(
                              fontWeight: FontWeight.w700,
                              color: colors.textPrimary),
                        ),
                        subtitle: Padding(
                          padding: const EdgeInsets.only(top: 4),
                          child: Wrap(
                            spacing: 8,
                            runSpacing: 4,
                            crossAxisAlignment: WrapCrossAlignment.center,
                            children: [
                              Container(
                                padding: const EdgeInsets.symmetric(
                                    horizontal: 7, vertical: 2),
                                decoration: BoxDecoration(
                                  color: colors.accentWash,
                                  borderRadius: BorderRadius.circular(999),
                                ),
                                child: Text(
                                  label,
                                  style: TextStyle(
                                    color: colors.accentText,
                                    fontSize: 10.5,
                                    fontWeight: FontWeight.w700,
                                  ),
                                ),
                              ),
                              Text(timeStr,
                                  style: NemoTheme.monoStyle(
                                      size: 12, color: colors.textSecondary)),
                            ],
                          ),
                        ),
                        trailing: Row(
                          mainAxisSize: MainAxisSize.min,
                          children: [
                            Switch(
                              value: item.enabled,
                              onChanged: (v) => ref
                                  .read(scheduleControllerProvider.notifier)
                                  .toggleEnabled(item, v),
                            ),
                            IconButton(
                              tooltip: 'Xóa lịch',
                              constraints: const BoxConstraints(
                                  minWidth: 48, minHeight: 48),
                              icon: Icon(CupertinoIcons.trash,
                                  size: 19, color: colors.danger),
                              onPressed: () => ref
                                  .read(scheduleControllerProvider.notifier)
                                  .remove(item.id),
                            ),
                          ],
                        ),
                      ),
                    );
                  },
                ),
              ),
            SliverToBoxAdapter(
              child:
                  SizedBox(height: 24 + MediaQuery.paddingOf(context).bottom),
            ),
          ],
        ),
      ),
    );
  }
}

class _ScheduleListHeader extends StatelessWidget {
  const _ScheduleListHeader({
    required this.count,
    required this.onAdd,
  });

  final int count;
  final VoidCallback onAdd;

  @override
  Widget build(BuildContext context) {
    final colors = context.nemoColors;
    final largeText = MediaQuery.textScalerOf(context).scale(14) >= 21;
    final titleRow = Row(
      mainAxisSize: MainAxisSize.min,
      children: [
        Flexible(
          child: Text(
            'Lịch đã đặt',
            maxLines: 1,
            overflow: TextOverflow.ellipsis,
            style: TextStyle(
              fontSize: 15,
              fontWeight: FontWeight.w700,
              color: colors.textPrimary,
            ),
          ),
        ),
        if (count > 0) ...[
          const SizedBox(width: 8),
          Container(
            padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 2),
            decoration: BoxDecoration(
              color: colors.accentWash,
              borderRadius: BorderRadius.circular(999),
            ),
            child: Text(
              '$count',
              style: NemoTheme.monoStyle(
                size: 11.5,
                color: colors.accentText,
                weight: FontWeight.w700,
              ),
            ),
          ),
        ],
      ],
    );
    final addBtn = FilledButton.icon(
      key: const Key('schedule_inline_add_button'),
      onPressed: onAdd,
      style: FilledButton.styleFrom(
        backgroundColor: NemoTheme.accent,
        foregroundColor: NemoTheme.accentInk,
        minimumSize: const Size(44, 44),
        padding: const EdgeInsets.symmetric(horizontal: 14, vertical: 10),
        shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(12)),
        textStyle: const TextStyle(
          fontFamily: NemoTheme.fontFamily,
          fontFamilyFallback: NemoTheme.fontFamilyFallback,
          fontSize: 13.5,
          fontWeight: FontWeight.w700,
        ),
      ),
      icon: const Icon(CupertinoIcons.add, size: 17),
      label: const Text('Thêm lịch'),
    );
    if (largeText) {
      return Wrap(
        spacing: 12,
        runSpacing: 8,
        crossAxisAlignment: WrapCrossAlignment.center,
        alignment: WrapAlignment.spaceBetween,
        children: [titleRow, addBtn],
      );
    }
    return Row(
      children: [
        Expanded(child: titleRow),
        const SizedBox(width: 12),
        addBtn,
      ],
    );
  }
}

class _KindTabPill extends StatelessWidget {
  const _KindTabPill({
    required this.label,
    required this.selected,
    required this.onTap,
  });

  final String label;
  final bool selected;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    final colors = context.nemoColors;
    return GestureDetector(
      onTap: onTap,
      child: Container(
        constraints: const BoxConstraints(minHeight: 40),
        alignment: Alignment.center,
        padding: const EdgeInsets.symmetric(horizontal: 12, vertical: 7),
        decoration: BoxDecoration(
          color: selected ? colors.accentWash : Colors.transparent,
          borderRadius: BorderRadius.circular(10),
        ),
        child: Text(
          label,
          style: TextStyle(
            fontSize: 12,
            fontWeight: selected ? FontWeight.w700 : FontWeight.w500,
            color: selected ? colors.accentText : colors.textSecondary,
          ),
        ),
      ),
    );
  }
}

class _SoundSettingRow extends StatefulWidget {
  const _SoundSettingRow({
    required this.label,
    required this.value,
    required this.options,
    required this.volumePct,
    required this.enabled,
    required this.onChanged,
    required this.onVolumeChanged,
    required this.onPreview,
  });

  final String label;
  final String value;
  final List<String> options;
  final int volumePct;
  final bool enabled;
  final ValueChanged<String> onChanged;
  final ValueChanged<int> onVolumeChanged;
  final VoidCallback onPreview;

  @override
  State<_SoundSettingRow> createState() => _SoundSettingRowState();
}

class _SoundSettingRowState extends State<_SoundSettingRow> {
  double? _draftVolume;

  @override
  Widget build(BuildContext context) {
    final colors = context.nemoColors;
    final vol = (_draftVolume ?? widget.volumePct.toDouble()).clamp(10.0, 100.0);
    final selected = widget.options.contains(widget.value)
        ? widget.value
        : widget.options.first;
    return Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      children: [
        Row(
          crossAxisAlignment: CrossAxisAlignment.center,
          children: [
            Expanded(
              child: DropdownButtonFormField<String>(
                key: ValueKey((selected, widget.options.length)),
                initialValue: selected,
                isExpanded: true,
                decoration: InputDecoration(
                  labelText: widget.label,
                  isDense: true,
                ),
                selectedItemBuilder: (context) => widget.options
                    .map((s) => Align(
                          alignment: AlignmentDirectional.centerStart,
                          child: Text(
                            AlarmSoundConfig.formatSoundLabel(s),
                            maxLines: 1,
                            overflow: TextOverflow.ellipsis,
                          ),
                        ))
                    .toList(),
                items: widget.options
                    .map((s) => DropdownMenuItem(
                          value: s,
                          child: Text(
                            AlarmSoundConfig.formatSoundLabel(s),
                            overflow: TextOverflow.ellipsis,
                          ),
                        ))
                    .toList(),
                onChanged: !widget.enabled
                    ? null
                    : (v) {
                        if (v != null) widget.onChanged(v);
                      },
              ),
            ),
            const SizedBox(width: 8),
            IconButton.outlined(
              tooltip: 'Nghe thử',
              constraints: const BoxConstraints(minWidth: 48, minHeight: 48),
              onPressed: widget.enabled ? widget.onPreview : null,
              icon: const Icon(CupertinoIcons.play_fill, size: 16),
            ),
          ],
        ),
        const SizedBox(height: 6),
        Row(
          children: [
            Text('Âm lượng',
                style: TextStyle(fontSize: 12.5, color: colors.textSecondary)),
            Expanded(
              child: Slider(
                value: vol,
                min: 10,
                max: 100,
                divisions: 18,
                onChanged: !widget.enabled
                    ? null
                    : (v) => setState(() => _draftVolume = v),
                onChangeEnd: !widget.enabled
                    ? null
                    : (v) {
                        setState(() => _draftVolume = null);
                        widget.onVolumeChanged(v.round());
                      },
              ),
            ),
            ConstrainedBox(
              constraints: const BoxConstraints(minWidth: 44),
              child: Text(
                '${vol.round()}%',
                textAlign: TextAlign.right,
                style: NemoTheme.monoStyle(
                    size: 12,
                    color: widget.enabled
                        ? colors.accentText
                        : colors.textSecondary),
              ),
            ),
          ],
        ),
      ],
    );
  }
}
