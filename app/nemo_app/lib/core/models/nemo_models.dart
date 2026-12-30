/// Immutable domain models shared across App Nemo features.
class NemoUser {
  const NemoUser({
    required this.id,
    required this.email,
    required this.displayName,
    this.authProvider = 'password',
    this.avatarUrl = '',
  });

  final String id;
  final String email;
  final String displayName;
  final String authProvider;
  final String avatarUrl;

  factory NemoUser.fromJson(Map<String, dynamic> json) => NemoUser(
        id: json['id'] as String? ?? '',
        email: json['email'] as String? ?? '',
        displayName: json['display_name'] as String? ?? '',
        authProvider: json['auth_provider'] as String? ?? 'password',
        avatarUrl: json['avatar_url'] as String? ?? '',
      );
}

class NemoDevice {
  const NemoDevice({
    required this.deviceId,
    required this.name,
    this.online = false,
    this.ownershipVersion,
    this.quickStartEnabled = false,
    this.graphicsV2Enabled = false,
    this.mcpDeviceId,
    this.batteryPct,
    this.wifiRssi,
    this.eyeTheme,
    this.soundPack,
    this.lastSeenAt,
  });

  final String deviceId;
  final String name;
  final bool online;
  final int? ownershipVersion;
  final bool quickStartEnabled;
  final bool graphicsV2Enabled;
  final String? mcpDeviceId;
  final int? batteryPct;
  final int? wifiRssi;
  final String? eyeTheme;
  final String? soundPack;
  final int? lastSeenAt;

  factory NemoDevice.fromJson(Map<String, dynamic> json) => NemoDevice(
        deviceId: json['device_id'] as String? ?? '',
        name: json['name'] as String? ?? 'Nemo',
        online: json['online'] as bool? ?? false,
        ownershipVersion: json['ownership_version'] as int?,
        quickStartEnabled: json['quick_start_enabled'] == true,
        graphicsV2Enabled: json['graphics_v2_enabled'] == true,
        mcpDeviceId: json['mcp_device_id'] as String?,
        batteryPct: json['battery_pct'] as int?,
        wifiRssi: json['wifi_rssi'] as int?,
        eyeTheme: json['eye_theme'] as String?,
        soundPack: json['sound_pack'] as String?,
        lastSeenAt: json['last_seen_at'] as int?,
      );
}

enum ScheduleKind { timer, alarm, reminder, dailyPlan, timetable, event }

class ScheduleItem {
  const ScheduleItem({
    required this.id,
    required this.deviceId,
    required this.kind,
    required this.title,
    required this.payload,
    this.enabled = true,
    this.version = 1,
  });

  final String id;
  final String deviceId;
  final ScheduleKind kind;
  final String title;
  final Map<String, dynamic> payload;
  final bool enabled;
  final int version;

  static ScheduleKind parseKind(String raw) {
    switch (raw) {
      case 'timer':
        return ScheduleKind.timer;
      case 'alarm':
        return ScheduleKind.alarm;
      case 'reminder':
        return ScheduleKind.reminder;
      case 'daily_plan':
        return ScheduleKind.dailyPlan;
      case 'timetable':
        return ScheduleKind.timetable;
      case 'event':
        return ScheduleKind.event;
      default:
        return ScheduleKind.reminder;
    }
  }

  String get kindWireName {
    switch (kind) {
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

  factory ScheduleItem.fromJson(Map<String, dynamic> json) => ScheduleItem(
        id: json['id'] as String? ?? '',
        deviceId: json['device_id'] as String? ?? '',
        kind: parseKind(json['kind'] as String? ?? ''),
        title: json['title'] as String? ?? '',
        payload: (json['payload'] as Map<String, dynamic>?) ?? const {},
        enabled: (json['enabled'] == true || json['enabled'] == 1),
        version: json['version'] as int? ?? 1,
      );

  Map<String, dynamic> toJson() => {
        'id': id,
        'device_id': deviceId,
        'kind': kindWireName,
        'title': title,
        'payload': payload,
        'enabled': enabled,
        'version': version,
      };
}

enum MemoryCategory { profile, preference, routine, contact, fact, note }

enum MemorySyncStatus { pending, synced, failed, pendingLink }

class MemoryItem {
  const MemoryItem({
    required this.id,
    required this.deviceId,
    required this.category,
    required this.content,
    this.enabled = true,
    this.syncStatus = MemorySyncStatus.pending,
    this.lastError,
  });

  final String id;
  final String deviceId;
  final MemoryCategory category;
  final String content;
  final bool enabled;
  final MemorySyncStatus syncStatus;
  final String? lastError;

  static MemoryCategory parseCategory(String raw) {
    return MemoryCategory.values.firstWhere(
      (c) => c.name == raw,
      orElse: () => MemoryCategory.note,
    );
  }

  static MemorySyncStatus parseSyncStatus(String raw) {
    switch (raw) {
      case 'synced':
        return MemorySyncStatus.synced;
      case 'failed':
        return MemorySyncStatus.failed;
      case 'pending_link':
        return MemorySyncStatus.pendingLink;
      default:
        return MemorySyncStatus.pending;
    }
  }

  factory MemoryItem.fromJson(Map<String, dynamic> json) => MemoryItem(
        id: json['id'] as String? ?? '',
        deviceId: json['device_id'] as String? ?? '',
        category: parseCategory(json['category'] as String? ?? ''),
        content: json['content'] as String? ?? '',
        enabled: (json['enabled'] == true || json['enabled'] == 1),
        syncStatus: parseSyncStatus(json['sync_status'] as String? ?? ''),
        lastError: json['last_error'] as String?,
      );
}

class NotifyPayload {
  const NotifyPayload({
    required this.appId,
    required this.sender,
    required this.body,
    this.durationMs = 6000,
    this.chime = true,
    required this.tsMs,
  });

  final String appId;
  final String sender;
  final String body;
  final int durationMs;
  final bool chime;
  final int tsMs;

  Map<String, dynamic> toRpcParams() => {
        'app_id': appId,
        'sender': sender,
        'body': body,
        'duration_ms': durationMs,
        'chime': chime,
        'ts_ms': tsMs,
      };
}

class MediaSyncPayload {
  const MediaSyncPayload({
    required this.state,
    required this.source,
    required this.title,
    required this.artist,
    required this.durationMs,
    required this.positionMs,
    required this.tsMs,
    this.accentRgb = '0x1DB954',
  });

  final String state;
  final String source;
  final String title;
  final String artist;
  final int durationMs;
  final int positionMs;
  final int tsMs;
  final String accentRgb;

  Map<String, dynamic> toRpcParams() => {
        'state': state,
        'source': source,
        'title': title,
        'artist': artist,
        'duration_ms': durationMs,
        'position_ms': positionMs,
        'ts_ms': tsMs,
        'accent_rgb': accentRgb,
      };
}

class VoiceUsageToday {
  const VoiceUsageToday({
    this.sessions = 0,
    this.usedSec = 0,
    this.limitSec = 1800,
    this.remainingSec = 1800,
  });

  final int sessions;
  final int usedSec;
  final int limitSec;
  final int remainingSec;

  factory VoiceUsageToday.fromJson(Map<String, dynamic> json) =>
      VoiceUsageToday(
        sessions: (json['sessions'] as num?)?.toInt() ?? 0,
        usedSec: (json['used_sec'] as num?)?.toInt() ?? 0,
        limitSec: (json['limit_sec'] as num?)?.toInt() ?? 1800,
        remainingSec: (json['remaining_sec'] as num?)?.toInt() ?? 1800,
      );
}

class VoiceSyncStatus {
  const VoiceSyncStatus({
    required this.status,
    this.appliedVersion,
    this.routeSynced = false,
  });

  final String status;
  final int? appliedVersion;
  final bool routeSynced;

  factory VoiceSyncStatus.fromJson(Map<String, dynamic> json) =>
      VoiceSyncStatus(
        status: json['status'] as String? ?? 'pending',
        appliedVersion: (json['applied_version'] as num?)?.toInt(),
        routeSynced: json['route_synced'] == true,
      );
}

class VoiceAssistantConfig {
  const VoiceAssistantConfig({
    required this.deviceId,
    this.mode = 'nemo_pilot',
    this.preset = 'vi_general',
    this.language = 'vi-VN',
    this.voice = '',
    this.voiceCatalog = const [],
    this.trialVoices = const [],
    this.customPrompt = '',
    this.idleSeconds = 20,
    this.maxSeconds = 300,
    this.wakeGreetingEnabled = false,
    this.dailyMinutesLimit = 30,
    this.configVersion = 1,
    this.gatewayEnabled = true,
    this.usageToday = const VoiceUsageToday(),
    this.syncStatus,
  });

  final String deviceId;
  final String mode;
  final String preset;
  final String language;
  final String voice;
  final List<String> voiceCatalog;
  final List<String> trialVoices;
  final String customPrompt;
  final int idleSeconds;
  final int maxSeconds;
  final bool wakeGreetingEnabled;
  final int dailyMinutesLimit;
  final int configVersion;
  final bool gatewayEnabled;
  final VoiceUsageToday usageToday;
  final VoiceSyncStatus? syncStatus;

  factory VoiceAssistantConfig.fromJson(Map<String, dynamic> json) {
    final usageRaw = json['usage_today'];
    final syncRaw = json['sync_status'];
    final catalog = json['voice_catalog'];
    List<String> readVoices(String key) {
      final values = catalog is Map ? catalog[key] : null;
      return values is List ? values.whereType<String>().toList() : const [];
    }

    return VoiceAssistantConfig(
      deviceId: json['device_id'] as String? ?? '',
      mode: json['mode'] as String? ?? 'xiaozhi',
      preset: json['preset'] as String? ?? 'vi_general',
      language: json['language'] as String? ?? 'vi-VN',
      voice: json['voice'] as String? ?? '',
      voiceCatalog: readVoices('voices'),
      trialVoices: readVoices('trial_voices'),
      customPrompt: json['custom_prompt'] as String? ?? '',
      idleSeconds: (json['idle_seconds'] as num?)?.toInt() ?? 20,
      maxSeconds: (json['max_seconds'] as num?)?.toInt() ?? 300,
      wakeGreetingEnabled: json['wake_greeting_enabled'] == true,
      dailyMinutesLimit: (json['daily_minutes_limit'] as num?)?.toInt() ?? 30,
      configVersion: (json['config_version'] as num?)?.toInt() ?? 1,
      gatewayEnabled: json['gateway_enabled'] != false,
      usageToday: usageRaw is Map
          ? VoiceUsageToday.fromJson(Map<String, dynamic>.from(usageRaw))
          : const VoiceUsageToday(),
      syncStatus: syncRaw is Map
          ? VoiceSyncStatus.fromJson(Map<String, dynamic>.from(syncRaw))
          : null,
    );
  }

  VoiceAssistantConfig copyWith({
    String? mode,
    String? preset,
    String? language,
    String? voice,
    String? customPrompt,
    int? idleSeconds,
    int? maxSeconds,
    bool? wakeGreetingEnabled,
    bool? gatewayEnabled,
    VoiceUsageToday? usageToday,
    VoiceSyncStatus? syncStatus,
  }) =>
      VoiceAssistantConfig(
        deviceId: deviceId,
        mode: mode ?? this.mode,
        preset: preset ?? this.preset,
        language: language ?? this.language,
        voice: voice ?? this.voice,
        voiceCatalog: voiceCatalog,
        trialVoices: trialVoices,
        customPrompt: customPrompt ?? this.customPrompt,
        idleSeconds: idleSeconds ?? this.idleSeconds,
        maxSeconds: maxSeconds ?? this.maxSeconds,
        wakeGreetingEnabled: wakeGreetingEnabled ?? this.wakeGreetingEnabled,
        dailyMinutesLimit: dailyMinutesLimit,
        configVersion: configVersion,
        gatewayEnabled: gatewayEnabled ?? this.gatewayEnabled,
        usageToday: usageToday ?? this.usageToday,
        syncStatus: syncStatus ?? this.syncStatus,
      );
}

class VoiceTranscriptMessage {
  const VoiceTranscriptMessage({
    required this.id,
    required this.deviceId,
    required this.sessionId,
    required this.role,
    required this.text,
    this.interrupted = false,
    this.partial = false,
    this.replySuggestions = const [],
    required this.createdAtMs,
  });

  final String id;
  final String deviceId;
  final String sessionId;
  final String role;
  final String text;
  final bool interrupted;
  final bool partial;
  /// Optional structured reply chips supplied by the backend/provider.
  final List<String> replySuggestions;
  final int createdAtMs;

  bool get isUser => role == 'user';
  DateTime get createdAt => DateTime.fromMillisecondsSinceEpoch(createdAtMs);

  factory VoiceTranscriptMessage.fromJson(Map<String, dynamic> json) {
    final rawSuggestions = json['reply_suggestions'];
    final suggestions = rawSuggestions is List
        ? rawSuggestions
            .whereType<String>()
            .map((s) => s.trim())
            .where((s) => s.isNotEmpty)
            .take(3)
            .toList(growable: false)
        : const <String>[];
    return VoiceTranscriptMessage(
      id: json['id'] as String? ?? '',
      deviceId: json['device_id'] as String? ?? '',
      sessionId: json['session_id'] as String? ?? '',
      role: json['role'] == 'user' ? 'user' : 'assistant',
      text: json['text'] as String? ?? '',
      interrupted: json['interrupted'] == true || json['interrupted'] == 1,
      partial: json['partial'] == true,
      replySuggestions: suggestions,
      createdAtMs: (json['created_at'] as num?)?.toInt() ??
          DateTime.now().millisecondsSinceEpoch,
    );
  }
}
