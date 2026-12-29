import 'package:dio/dio.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/models/nemo_models.dart';
import '../../core/network/api_client.dart';
import '../pairing/device_controller.dart';

class AlarmSoundConfig {
  const AlarmSoundConfig({
    this.alarmSound = 'alarms/apple_reflection_glow.ogg',
    this.notifySound = 'notify/ios_tri_glass.ogg',
    this.alarmVolumePct = 85,
    this.notifyVolumePct = 80,
  });

  final String alarmSound;
  final String notifySound;
  final int alarmVolumePct;
  final int notifyVolumePct;

  AlarmSoundConfig copyWith({
    String? alarmSound,
    String? notifySound,
    int? alarmVolumePct,
    int? notifyVolumePct,
  }) =>
      AlarmSoundConfig(
        alarmSound: alarmSound ?? this.alarmSound,
        notifySound: notifySound ?? this.notifySound,
        alarmVolumePct: alarmVolumePct ?? this.alarmVolumePct,
        notifyVolumePct: notifyVolumePct ?? this.notifyVolumePct,
      );

  factory AlarmSoundConfig.fromJson(Map<String, dynamic> json) =>
      AlarmSoundConfig(
        alarmSound: (json['alarm_sound'] as String?)?.isNotEmpty == true
            ? json['alarm_sound'] as String
            : 'alarms/apple_reflection_glow.ogg',
        notifySound: (json['notify_sound'] as String?)?.isNotEmpty == true
            ? json['notify_sound'] as String
            : 'notify/ios_tri_glass.ogg',
        alarmVolumePct:
            ((json['alarm_volume_pct'] as num?)?.toInt() ?? 85).clamp(10, 100),
        notifyVolumePct:
            ((json['notify_volume_pct'] as num?)?.toInt() ?? 80).clamp(10, 100),
      );

  static const Map<String, String> _curatedLabels = {
    'alarms/apple_reflection_glow.ogg': 'Apple · Reflection Glow',
    'alarms/apple_radial_chimes.ogg': 'Apple · Radial Chimes',
    'alarms/apple_canopy_breeze.ogg': 'Apple · Canopy Breeze',
    'alarms/apple_daybreak_silk.ogg': 'Apple · Daybreak Silk',
    'alarms/samsung_horizon_dawn.ogg': 'Samsung · Horizon Dawn',
    'alarms/samsung_galaxy_breeze.ogg': 'Samsung · Galaxy Breeze',
    'alarms/samsung_morning_petal.ogg': 'Samsung · Morning Petal',
    'alarms/pixel_bright_morning.ogg': 'Pixel · Bright Morning',
    'alarms/pixel_fresh_adventure.ogg': 'Pixel · Fresh Adventure',
    'alarms/nordic_aurora_bells.ogg': 'Nordic · Aurora Bells',
    'alarms/cyber_pulse_wake.ogg': 'Cyber · Pulse Wake',
    'alarms/nemo_happy_morning.ogg': 'Nemo · Happy Morning',
    'notify/ios_tri_glass.ogg': 'Apple · Tri-Glass',
    'notify/ios_aurora_ping.ogg': 'Apple · Aurora Ping',
    'notify/galaxy_spaceline.ogg': 'Samsung · Spaceline',
    'notify/galaxy_skyline.ogg': 'Samsung · Skyline',
    'notify/pixel_popcorn_chime.ogg': 'Pixel · Popcorn Chime',
    'notify/nemo_cyber_ping.ogg': 'Nemo · Cyber Ping',
    'synth:ta_da': 'Mặc định · Vui tươi',
    'synth:idea_ding': 'Mặc định · Tinh gọn',
    'synth:wake_ack': 'Mặc định · Chào bạn',
    'synth:boot_greeting': 'Mặc định · Khởi động',
  };

  static String formatSoundLabel(String path) {
    final curated = _curatedLabels[path];
    if (curated != null) return curated;
    final file = path.split('/').last;
    final stem =
        file.replaceAll(RegExp(r'\.(ogg|wav|mp3)$', caseSensitive: false), '');
    final parts = stem.split(RegExp(r'[_-]+')).where((s) => s.isNotEmpty);
    return parts
        .map((w) => w[0].toUpperCase() + (w.length > 1 ? w.substring(1) : ''))
        .join(' ');
  }
}

class ScheduleState {
  const ScheduleState({
    this.items = const [],
    this.filterKind,
    this.loaded = false,
    this.loading = false,
    this.syncing = false,
    this.error,
    this.soundConfig = const AlarmSoundConfig(),
    this.alarmSounds = const [
      'alarms/apple_reflection_glow.ogg',
      'alarms/apple_radial_chimes.ogg',
      'alarms/apple_canopy_breeze.ogg',
      'alarms/apple_daybreak_silk.ogg',
      'alarms/samsung_horizon_dawn.ogg',
      'alarms/samsung_galaxy_breeze.ogg',
      'alarms/samsung_morning_petal.ogg',
      'alarms/pixel_bright_morning.ogg',
      'alarms/pixel_fresh_adventure.ogg',
      'alarms/nordic_aurora_bells.ogg',
      'alarms/cyber_pulse_wake.ogg',
      'alarms/nemo_happy_morning.ogg',
      'synth:ta_da',
      'synth:idea_ding',
      'synth:wake_ack',
      'synth:boot_greeting',
    ],
    this.notifySounds = const [
      'notify/ios_tri_glass.ogg',
      'notify/ios_aurora_ping.ogg',
      'notify/galaxy_spaceline.ogg',
      'notify/galaxy_skyline.ogg',
      'notify/pixel_popcorn_chime.ogg',
      'notify/nemo_cyber_ping.ogg',
      'synth:idea_ding',
      'synth:ta_da',
      'synth:wake_ack',
      'synth:boot_greeting',
    ],
    this.soundLoaded = false,
    this.savingSound = false,
  });

  final List<ScheduleItem> items;
  final ScheduleKind? filterKind;
  final bool loaded;
  final bool loading;
  final bool syncing;
  final String? error;
  final AlarmSoundConfig soundConfig;
  final List<String> alarmSounds;
  final List<String> notifySounds;
  final bool soundLoaded;
  final bool savingSound;

  List<ScheduleItem> get visibleItems {
    if (filterKind == null) return items;
    return items.where((e) => e.kind == filterKind).toList();
  }

  ScheduleState copyWith({
    List<ScheduleItem>? items,
    ScheduleKind? filterKind,
    bool clearFilter = false,
    bool? loaded,
    bool? loading,
    bool? syncing,
    String? error,
    AlarmSoundConfig? soundConfig,
    List<String>? alarmSounds,
    List<String>? notifySounds,
    bool? soundLoaded,
    bool? savingSound,
  }) =>
      ScheduleState(
        items: items ?? this.items,
        filterKind: clearFilter ? null : (filterKind ?? this.filterKind),
        loaded: loaded ?? this.loaded,
        loading: loading ?? this.loading,
        syncing: syncing ?? this.syncing,
        error: error,
        soundConfig: soundConfig ?? this.soundConfig,
        alarmSounds: alarmSounds ?? this.alarmSounds,
        notifySounds: notifySounds ?? this.notifySounds,
        soundLoaded: soundLoaded ?? this.soundLoaded,
        savingSound: savingSound ?? this.savingSound,
      );
}

class CalendarSyncPreflight {
  const CalendarSyncPreflight({
    required this.existingEnabledTimedCount,
    required this.availableNewTimedSlots,
    required this.toApplyNow,
    required this.deferredOverflow,
    this.error,
  });

  final int existingEnabledTimedCount;
  final int availableNewTimedSlots;
  final List<Map<String, dynamic>> toApplyNow;
  final List<Map<String, dynamic>> deferredOverflow;
  final String? error;

  int get totalIncoming => toApplyNow.length + deferredOverflow.length;
  bool get hasDeferredOverflow => deferredOverflow.isNotEmpty;
}

class CalendarDeviceSyncResult {
  const CalendarDeviceSyncResult({
    this.synced = false,
    this.appliedCount = 0,
    this.olderFirmware = false,
    this.error,
  });

  final bool synced;
  final int appliedCount;
  final bool olderFirmware;
  final String? error;
}

class CalendarImportResult {
  const CalendarImportResult({
    this.totalRequested = 0,
    this.imported = 0,
    this.updated = 0,
    this.alreadySynced = 0,
    this.skippedCapacity = 0,
    this.existingPreservedCount = 0,
    this.failedRows = const [],
    this.cancelled = false,
    this.deviceSynced = false,
    this.deviceAppliedCount = 0,
    this.olderFirmware = false,
    this.deviceError,
    this.error,
  });

  final int totalRequested;
  final int imported;
  final int updated;
  final int alreadySynced;
  final int skippedCapacity;
  final int existingPreservedCount;
  final List<Map<String, dynamic>> failedRows;
  final bool cancelled;
  final bool deviceSynced;
  final int deviceAppliedCount;
  final bool olderFirmware;
  final String? deviceError;
  final String? error;

  int get cloudSaved => imported + updated + alreadySynced;
  int get deferredOverflowCount => skippedCapacity;
  int get processed => cloudSaved;
  bool get hasFailures => failedRows.isNotEmpty;
}

class ScheduleController extends StateNotifier<ScheduleState> {
  /// Matches ESP32 firmware `DeskbotRtcScheduler::kMaxDatedEvents`.
  static const int maxDeviceUpcomingEvents = 32;

  ScheduleController({
    required NemoApiClient api,
    required DeviceController deviceCtrl,
  })  : _api = api,
        _deviceCtrl = deviceCtrl,
        _boundId = deviceCtrl.selectedId,
        super(const ScheduleState());

  static String calendarKeyForRow(Map<String, dynamic> row) {
    final timestamp = row['start_ms'] as int;
    final occurrence = row['recurring'] == true ? ':$timestamp' : '';
    return '${row['source_kind']}:${row['id']}$occurrence';
  }

  static bool isUpcomingTimedPayload(Map<dynamic, dynamic> payload, int nowMs) {
    final start = payload['start_ms'];
    return start is num &&
        start > nowMs &&
        payload['all_day'] != true;
  }

  final NemoApiClient _api;
  final DeviceController _deviceCtrl;
  final String? _boundId;
  bool get _current =>
      mounted && _boundId != null && _boundId == _deviceCtrl.selectedId;

  String? get _deviceId => _current ? _boundId : null;

  void setFilter(ScheduleKind? kind) {
    state = state.copyWith(filterKind: kind, clearFilter: kind == null);
  }

  Future<void> ensureLoaded() async {
    if (state.loaded || state.loading) return;
    await load();
  }

  Future<void> load() async {
    final devId = _deviceId;
    if (devId == null) return;
    state = state.copyWith(loading: true, error: null);
    try {
      final resp = await _api.raw
          .get<Map<String, dynamic>>('/api/v1/devices/$devId/schedules');
      final rawList = (resp.data?['items'] as List<dynamic>?) ?? const [];
      final items = rawList
          .whereType<Map<String, dynamic>>()
          .map(ScheduleItem.fromJson)
          .toList();
      if (!_current) return;
      state = state.copyWith(items: items, loaded: true, loading: false);
    } on DioException catch (e) {
      if (!_current) return;
      state = state.copyWith(
          loading: false, error: _err(e, 'Không tải được lịch trình'));
    }
  }

  Future<void> ensureSoundsLoaded() async {
    if (state.soundLoaded || !_deviceCtrl.state.ready) return;
    await loadSounds();
  }

  Future<void> loadSounds() async {
    if (!_current || !_deviceCtrl.state.ready) return;
    try {
      final reply =
          await _deviceCtrl.sendRpc('alarm', params: {'action': 'get_sounds'});
      if (!_current || reply['ok'] != true || reply['data'] is! Map) return;
      final data = Map<String, dynamic>.from(reply['data'] as Map);
      final builtin = ((data['builtin'] as List?) ?? const [])
          .whereType<String>()
          .toList();
      final alarmsRaw = ((data['alarms'] as List?) ?? const [])
          .whereType<String>()
          .toList();
      final notifyRaw = ((data['notify'] as List?) ?? const [])
          .whereType<String>()
          .toList();
      final cfgRaw = data['config'] is Map
          ? Map<String, dynamic>.from(data['config'] as Map)
          : const <String, dynamic>{};
      final nextCfg = AlarmSoundConfig.fromJson(cfgRaw);

      final alarmOptions = <String>{
        ...alarmsRaw,
        ...builtin,
        nextCfg.alarmSound,
      }.toList();
      final notifyOptions = <String>{
        ...notifyRaw,
        ...builtin,
        nextCfg.notifySound,
      }.toList();

      state = state.copyWith(
        soundConfig: nextCfg,
        alarmSounds: alarmOptions.isEmpty ? state.alarmSounds : alarmOptions,
        notifySounds:
            notifyOptions.isEmpty ? state.notifySounds : notifyOptions,
        soundLoaded: true,
      );
    } catch (_) {
      // Keep local defaults on older firmware without get_sounds.
    }
  }

  Future<bool> saveSoundConfig(AlarmSoundConfig next) async {
    if (!_current || !_deviceCtrl.state.ready) return false;
    final prev = state.soundConfig;
    state = state.copyWith(soundConfig: next, savingSound: true);
    try {
      final reply = await _deviceCtrl.sendRpc('alarm', params: {
        'action': 'set_sound_config',
        'alarm_sound': next.alarmSound,
        'notify_sound': next.notifySound,
        'alarm_volume_pct': next.alarmVolumePct,
        'notify_volume_pct': next.notifyVolumePct,
      });
      if (!_current) return false;
      final data = reply['data'];
      if (reply['ok'] != true ||
          (data is Map && data['persisted'] == false)) {
        state = state.copyWith(soundConfig: prev, savingSound: false);
        return false;
      }
      state = state.copyWith(soundLoaded: true, savingSound: false);
      return true;
    } catch (_) {
      if (_current) {
        state = state.copyWith(soundConfig: prev, savingSound: false);
      }
      return false;
    }
  }

  Future<void> previewSound(String sound, int volumePct) async {
    if (!_current || !_deviceCtrl.state.ready) return;
    try {
      await _deviceCtrl.sendRpc('alarm', params: {
        'action': 'preview_sound',
        'sound': sound,
        'volume_pct': volumePct.clamp(10, 100),
      });
    } catch (_) {}
  }

  Future<bool> create({
    required ScheduleKind kind,
    required String title,
    required Map<String, dynamic> payload,
  }) async {
    final devId = _deviceId;
    if (devId == null) return false;
    state = state.copyWith(syncing: true, error: null);
    try {
      await _api.raw.post<Map<String, dynamic>>(
        '/api/v1/devices/$devId/schedules',
        data: {
          'kind': _wireKind(kind),
          'title': title.trim(),
          'payload': payload,
          'enabled': true,
        },
      );
      if (!_current) return false;
      await load();
      if (!_current) return false;
      await pushBundleToDeskbot();
      if (!_current) return false;
      state = state.copyWith(syncing: false);
      return true;
    } on DioException catch (e) {
      if (!_current) return false;
      state =
          state.copyWith(syncing: false, error: _err(e, 'Không tạo được lịch'));
      return false;
    }
  }

  Future<void> toggleEnabled(ScheduleItem item, bool enabled) async {
    final devId = _deviceId;
    if (devId == null || item.deviceId != devId) return;
    try {
      await _api.raw.put<Map<String, dynamic>>(
        '/api/v1/devices/$devId/schedules/${item.id}',
        data: {'enabled': enabled},
      );
      if (!_current) return;
      await load();
      if (!_current) return;
      if (item.payload.containsKey('calendar_key')) {
        await syncDatedCalendar();
      } else {
        await pushBundleToDeskbot();
      }
    } catch (_) {}
  }

  Future<void> remove(String id) async {
    final devId = _deviceId;
    if (devId == null) return;
    final dated = state.items.any(
        (item) => item.id == id && item.payload.containsKey('calendar_key'));
    try {
      await _api.raw.delete<void>('/api/v1/devices/$devId/schedules/$id');
      if (!_current) return;
      await load();
      if (!_current) return;
      if (dated) {
        await syncDatedCalendar();
      } else {
        await pushBundleToDeskbot();
      }
    } catch (_) {}
  }

  CalendarSyncPreflight _computePreflight({
    required List<ScheduleItem> saved,
    required List<Map<String, dynamic>> rows,
    required int nowMs,
  }) {
    // Deduplicate incoming occurrences by stable identity and sort nearest first.
    final deduped = <String, Map<String, dynamic>>{};
    for (final row in rows) {
      if (row['id'] is! String || row['start_ms'] is! int) continue;
      final title = (row['title'] as String? ?? '').trim();
      if (title.isEmpty) continue;
      deduped[calendarKeyForRow(row)] = {...row, 'title': title};
    }
    final ordered = deduped.entries.toList()
      ..sort((a, b) =>
          (a.value['start_ms'] as int).compareTo(b.value['start_ms'] as int));

    // Preserve ALL existing ENABLED upcoming timed schedules first.
    // Disabled/cancelled schedules do not occupy robot alarm slots.
    final existingEnabledTimedKeys = <String>{
      for (final item in saved)
        if (item.enabled &&
            item.payload['calendar_key'] is String &&
            isUpcomingTimedPayload(item.payload, nowMs))
          item.payload['calendar_key'] as String,
    };
    final existingCount = existingEnabledTimedKeys.length;
    final slotsLeft =
        (maxDeviceUpcomingEvents - existingCount).clamp(0, maxDeviceUpcomingEvents);

    final reservedKeys = {...existingEnabledTimedKeys};
    final toApplyNow = <Map<String, dynamic>>[];
    final deferredOverflow = <Map<String, dynamic>>[];
    for (final entry in ordered) {
      final isTimedUpcoming = isUpcomingTimedPayload(entry.value, nowMs);
      if (isTimedUpcoming && !reservedKeys.contains(entry.key)) {
        if (reservedKeys.length >= maxDeviceUpcomingEvents) {
          deferredOverflow.add(entry.value);
          continue;
        }
        reservedKeys.add(entry.key);
      }
      toApplyNow.add(entry.value);
    }

    return CalendarSyncPreflight(
      existingEnabledTimedCount: existingCount,
      availableNewTimedSlots: slotsLeft,
      toApplyNow: toApplyNow,
      deferredOverflow: deferredOverflow,
    );
  }

  /// Preflights the full merged existing-enabled + incoming calendar set before
  /// writing any Cloud row or replacing robot alarms.
  Future<CalendarSyncPreflight> preflightCalendarImport(
    List<Map<String, dynamic>> rows,
  ) async {
    final id = _deviceId;
    if (id == null) {
      return CalendarSyncPreflight(
        existingEnabledTimedCount: 0,
        availableNewTimedSlots: maxDeviceUpcomingEvents,
        toApplyNow: const [],
        deferredOverflow: rows,
        error: 'Chưa chọn robot Deskbot.',
      );
    }
    try {
      final existing = await _api.raw
          .get<Map<String, dynamic>>('/api/v1/devices/$id/schedules');
      final saved = (existing.data?['items'] as List? ?? [])
          .whereType<Map>()
          .map((v) => ScheduleItem.fromJson(Map<String, dynamic>.from(v)))
          .toList();
      return _computePreflight(
        saved: saved,
        rows: rows,
        nowMs: DateTime.now().millisecondsSinceEpoch,
      );
    } catch (_) {
      return CalendarSyncPreflight(
        existingEnabledTimedCount: 0,
        availableNewTimedSlots: maxDeviceUpcomingEvents,
        toApplyNow: const [],
        deferredOverflow: rows,
        error: 'Chưa kiểm tra được lịch hiện có trên Cloud.',
      );
    }
  }

  // Import dated items in bounded sequential Cloud-only batches with idempotent
  // keys, preserving all existing enabled schedules and replacing the robot's
  // dated event list AT MOST ONCE after preflight passes (<= 32 items).
  Future<CalendarImportResult> importCalendarBatch(
    List<Map<String, dynamic>> rows, {
    bool Function()? isCancelled,
    void Function(int done, int total)? onProgress,
    int batchSize = 10,
  }) async {
    final id = _deviceId;
    if (id == null || state.syncing) {
      return CalendarImportResult(
        totalRequested: rows.length,
        error: 'Chưa sẵn sàng đồng bộ lịch.',
      );
    }
    if (rows.isEmpty) {
      return const CalendarImportResult();
    }

    state = state.copyWith(syncing: true, error: null);
    var imported = 0;
    var updated = 0;
    var alreadySynced = 0;
    var skippedCapacity = 0;
    var existingPreservedCount = 0;
    var cancelled = false;
    final failedRows = <Map<String, dynamic>>[];

    try {
      final url = '/api/v1/devices/$id/schedules';
      final existing = await _api.raw.get<Map<String, dynamic>>(url);
      if (!_current) {
        return CalendarImportResult(
          totalRequested: rows.length,
          cancelled: true,
        );
      }

      final saved = (existing.data?['items'] as List? ?? [])
          .whereType<Map>()
          .map((value) =>
              ScheduleItem.fromJson(Map<String, dynamic>.from(value)))
          .toList();
      final byKey = <String, ScheduleItem>{
        for (final item in saved)
          if (item.payload['calendar_key'] is String)
            item.payload['calendar_key'] as String: item
      };

      final nowMs = DateTime.now().millisecondsSinceEpoch;
      final preflight =
          _computePreflight(saved: saved, rows: rows, nowMs: nowMs);
      existingPreservedCount = preflight.existingEnabledTimedCount;
      skippedCapacity = preflight.deferredOverflow.length;

      final eligible = preflight.toApplyNow;
      final total = eligible.length;
      final safeBatch = batchSize < 1 ? 1 : batchSize;
      var done = 0;
      onProgress?.call(done, total);

      // Batch ONLY Cloud writes; NEVER invoke robot replacement RPC mid-loop.
      for (var start = 0; start < eligible.length; start += safeBatch) {
        final end = (start + safeBatch) < eligible.length
            ? start + safeBatch
            : eligible.length;
        for (var i = start; i < end; i++) {
          if (!_current || isCancelled?.call() == true) {
            cancelled = true;
            break;
          }
          final row = eligible[i];
          final key = calendarKeyForRow(row);
          final timestamp = row['start_ms'] as int;
          final date = DateTime.fromMillisecondsSinceEpoch(timestamp);
          final title = (row['title'] as String).trim();
          final allDay = row['all_day'] == true;
          final sourceKind = row['source_kind'] as String? ?? 'calendar';
          final data = {
            'kind': 'event',
            'title': title,
            'payload': {
              'calendar_key': key,
              'source_kind': sourceKind,
              'start_ms': timestamp,
              'all_day': allDay,
              'date': date.toIso8601String().split('T').first,
              'hour': date.hour,
              'minute': date.minute,
            },
          };

          final previous = byKey[key];
          try {
            if (previous != null) {
              final prevStart = previous.payload['start_ms'];
              final prevAllDay = previous.payload['all_day'] == true;
              final unchanged = previous.title == title &&
                  prevStart == timestamp &&
                  prevAllDay == allDay;
              if (unchanged) {
                alreadySynced++;
              } else {
                await _api.raw.put<Map<String, dynamic>>(
                    '$url/${previous.id}',
                    data: data);
                updated++;
              }
            } else {
              final response =
                  await _api.raw.post<Map<String, dynamic>>(url, data: data);
              final created = response.data?['item'];
              if (created is Map) {
                byKey[key] =
                    ScheduleItem.fromJson(Map<String, dynamic>.from(created));
              }
              imported++;
            }
          } catch (_) {
            failedRows.add(row);
          } finally {
            done++;
            onProgress?.call(done, total);
          }
        }
        if (cancelled) break;
      }

      if (!_current) {
        return CalendarImportResult(
          totalRequested: preflight.totalIncoming,
          imported: imported,
          updated: updated,
          alreadySynced: alreadySynced,
          skippedCapacity: skippedCapacity,
          existingPreservedCount: existingPreservedCount,
          failedRows: failedRows,
          cancelled: true,
        );
      }

      await load();
      final devResult = _current
          ? await _syncDatedCalendarDetailed()
          : const CalendarDeviceSyncResult(error: 'Đã đổi thiết bị.');
      final errorMsg = failedRows.isNotEmpty
          ? 'Chưa lưu được ${failedRows.length} mục trên Cloud. Có thể thử lại mục lỗi.'
          : null;
      if (_current && errorMsg != null) {
        state = state.copyWith(error: errorMsg);
      }
      return CalendarImportResult(
        totalRequested: preflight.totalIncoming,
        imported: imported,
        updated: updated,
        alreadySynced: alreadySynced,
        skippedCapacity: skippedCapacity,
        existingPreservedCount: existingPreservedCount,
        failedRows: failedRows,
        cancelled: cancelled,
        deviceSynced: devResult.synced,
        deviceAppliedCount: devResult.appliedCount,
        olderFirmware: devResult.olderFirmware,
        deviceError: devResult.error,
        error: errorMsg,
      );
    } catch (_) {
      const msg = 'Chưa lưu được toàn bộ lịch. Có thể thử đồng bộ lại.';
      if (_current) state = state.copyWith(error: msg);
      return CalendarImportResult(
        totalRequested: rows.length,
        imported: imported,
        updated: updated,
        alreadySynced: alreadySynced,
        skippedCapacity: skippedCapacity,
        existingPreservedCount: existingPreservedCount,
        failedRows: failedRows.isEmpty ? rows : failedRows,
        error: msg,
      );
    } finally {
      if (_current) state = state.copyWith(syncing: false);
    }
  }

  Future<bool> importCalendar(List<Map<String, dynamic>> rows) async {
    final res = await importCalendarBatch(rows);
    return !res.hasFailures && !res.cancelled && res.deviceSynced;
  }

  Future<bool>? _calendarSync;
  Future<bool> syncDatedCalendar() {
    final previous = _calendarSync;
    if (previous != null) return previous.then((_) => syncDatedCalendar());
    final pending = _syncDatedCalendarDetailed().then((r) => r.synced);
    _calendarSync = pending;
    return pending.whenComplete(() {
      if (identical(_calendarSync, pending)) _calendarSync = null;
    });
  }

  Future<CalendarDeviceSyncResult> _syncDatedCalendarDetailed() async {
    final id = _deviceId;
    if (id == null) {
      return const CalendarDeviceSyncResult(error: 'Chưa chọn thiết bị.');
    }
    try {
      final response = await _api.raw
          .get<Map<String, dynamic>>('/api/v1/devices/$id/schedules/bundle');
      if (!_current || response.data?['device_id'] != id) {
        return const CalendarDeviceSyncResult(error: 'Đã đổi thiết bị.');
      }
      final nowMs = DateTime.now().millisecondsSinceEpoch;
      final eligible = (response.data?['items'] as List? ?? [])
          .whereType<Map>()
          .where((item) =>
              item['enabled'] != false &&
              item['enabled'] != 0 &&
              item['payload'] is Map &&
              isUpcomingTimedPayload(item['payload'] as Map, nowMs))
          .toList()
        ..sort((a, b) => ((a['payload']['start_ms'] as num)
            .compareTo(b['payload']['start_ms'] as num)));

      // Fail closed rather than silently dropping prior enabled events on robot.
      if (eligible.length > maxDeviceUpcomingEvents) {
        return CalendarDeviceSyncResult(
          synced: false,
          appliedCount: 0,
          error:
              'Đang có ${eligible.length} sự kiện sắp tới vượt giới hạn $maxDeviceUpcomingEvents trên Nemo — chưa ghi đè lịch trên robot.',
        );
      }

      final rows = eligible
          .map((item) => {
                'title': item['title'],
                'payload': {
                  'start_ms': item['payload']['start_ms'],
                  'all_day': item['payload']['all_day'] == true,
                }
              })
          .toList();
      final reply =
          await _deviceCtrl.sendRpc('calendar_sync', params: {'items': rows});
      if (!_current) {
        return const CalendarDeviceSyncResult(error: 'Đã đổi thiết bị.');
      }
      if (reply['ok'] != true) {
        final rawErr = (reply['error'] ?? '').toString().toLowerCase();
        final unsupported = rawErr.contains('unknown') ||
            rawErr.contains('unsupported') ||
            rawErr.contains('not found');
        return CalendarDeviceSyncResult(
          synced: false,
          appliedCount: 0,
          olderFirmware: unsupported,
          error: unsupported
              ? 'Firmware hiện tại chưa hỗ trợ đồng bộ lịch trực tiếp lên Nemo (đã lưu trên Cloud).'
              : 'Nemo chưa xác nhận cập nhật lịch (đã lưu trên Cloud).',
        );
      }
      final data = reply['data'];
      final persisted = data is Map && data['persisted'] == true;
      final ackCount = data is Map && data['count'] is num
          ? (data['count'] as num).toInt()
          : -1;
      if (!persisted || ackCount != rows.length) {
        return CalendarDeviceSyncResult(
          synced: false,
          appliedCount: 0,
          error:
              'Xác nhận từ Nemo không khớp (${ackCount < 0 ? "?" : ackCount}/${rows.length}). Đã lưu trên Cloud.',
        );
      }
      return CalendarDeviceSyncResult(
        synced: true,
        appliedCount: ackCount,
      );
    } catch (_) {
      return const CalendarDeviceSyncResult(
        synced: false,
        error: 'Chưa kết nối được Nemo để áp dụng lịch (đã lưu trên Cloud).',
      );
    }
  }

  Future<bool> pushBundleToDeskbot() async {
    final devId = _deviceId;
    if (devId == null) return false;
    try {
      final resp = await _api.raw.get<Map<String, dynamic>>(
        '/api/v1/devices/$devId/schedules/bundle',
      );
      final bundle = resp.data;
      if (_current && bundle != null && bundle['device_id'] == devId) {
        final reply = await _deviceCtrl.sendRpc('schedule_sync', params: {
          'action': 'sync',
          'version': bundle['version'] ?? 1,
          'items': bundle['items'] ?? const [],
        });
        return _current &&
            reply['ok'] == true &&
            reply['data'] is Map &&
            reply['data']['sd_persisted'] == true;
      }
    } catch (_) {
      // Leave the Cloud copy available for a subsequent explicit retry.
    }
    return false;
  }

  static String _wireKind(ScheduleKind k) {
    switch (k) {
      case ScheduleKind.timer:
        return 'timer';
      case ScheduleKind.alarm:
        return 'alarm';
      case ScheduleKind.reminder:
        return 'reminder';
      case ScheduleKind.dailyPlan:
        return 'daily_plan';
      case ScheduleKind.timetable:
        return 'timetable';
      case ScheduleKind.event:
        return 'event';
    }
  }

  String _err(DioException e, String fallback) {
    final data = e.response?.data;
    if (data is Map && data['error'] is String) return data['error'] as String;
    return fallback;
  }
}
