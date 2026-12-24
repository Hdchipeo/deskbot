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

class ScheduleController extends StateNotifier<ScheduleState> {
  ScheduleController({
    required NemoApiClient api,
    required DeviceController deviceCtrl,
  })  : _api = api,
        _deviceCtrl = deviceCtrl,
        _boundId = deviceCtrl.selectedId,
        super(const ScheduleState());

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

  // Import selected dated items. Existing imported occurrences are updated in
  // place, and other schedules on the robot are left intact.
  Future<bool> importCalendar(List<Map<String, dynamic>> rows) async {
    final id = _deviceId;
    if (id == null || state.syncing) return false;
    state = state.copyWith(syncing: true, error: null);
    try {
      final url = '/api/v1/devices/$id/schedules';
      final existing = await _api.raw.get<Map<String, dynamic>>(url);
      final saved = (existing.data?['items'] as List? ?? [])
          .whereType<Map>()
          .map((value) =>
              ScheduleItem.fromJson(Map<String, dynamic>.from(value)));
      final byKey = {
        for (final item in saved)
          if (item.payload['calendar_key'] is String)
            item.payload['calendar_key']: item
      };
      for (final row in rows) {
        if (!_current) return false;
        final timestamp = row['start_ms'] as int;
        final date = DateTime.fromMillisecondsSinceEpoch(timestamp);
        final occurrence = row['recurring'] == true ? ':$timestamp' : '';
        final key = '${row['source_kind']}:${row['id']}$occurrence';
        final data = {
          'kind': 'event',
          'title': row['title'],
          'payload': {
            'calendar_key': key,
            'source_kind': row['source_kind'],
            'start_ms': timestamp,
            'all_day': row['all_day'] == true,
            'date': date.toIso8601String().split('T').first,
            'hour': date.hour,
            'minute': date.minute,
          },
        };
        final previous = byKey[key];
        if (previous != null) {
          await _api.raw
              .put<Map<String, dynamic>>('$url/${previous.id}', data: data);
        } else {
          final response =
              await _api.raw.post<Map<String, dynamic>>(url, data: data);
          final created = response.data?['item'];
          if (created is Map<String, dynamic>)
            byKey[key] = ScheduleItem.fromJson(created);
        }
      }
      if (!_current) return false;
      await load();
      if (!_current) return false;
      return await syncDatedCalendar();
    } catch (_) {
      if (_current)
        state = state.copyWith(
            error: 'Chưa lưu được toàn bộ lịch. Có thể thử đồng bộ lại.');
      return false;
    } finally {
      if (_current) state = state.copyWith(syncing: false);
    }
  }

  Future<bool>? _calendarSync;
  Future<bool> syncDatedCalendar() {
    final previous = _calendarSync;
    if (previous != null) return previous.then((_) => syncDatedCalendar());
    final pending = _syncDatedCalendar();
    _calendarSync = pending;
    return pending.whenComplete(() {
      if (identical(_calendarSync, pending)) _calendarSync = null;
    });
  }

  Future<bool> _syncDatedCalendar() async {
    final id = _deviceId;
    if (id == null) return false;
    try {
      final response = await _api.raw
          .get<Map<String, dynamic>>('/api/v1/devices/$id/schedules/bundle');
      if (!_current || response.data?['device_id'] != id) return false;
      final rows = (response.data?['items'] as List? ?? [])
          .whereType<Map>()
          .where((item) =>
              item['payload'] is Map &&
              item['payload']['start_ms'] is num &&
              item['payload']['start_ms'] >
                  DateTime.now().millisecondsSinceEpoch &&
              item['payload']['all_day'] != true)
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
      return _current &&
          reply['ok'] == true &&
          reply['data'] is Map &&
          reply['data']['persisted'] == true;
    } catch (_) {
      return false;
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
