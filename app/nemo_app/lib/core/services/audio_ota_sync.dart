import 'package:dio/dio.dart';

class AudioCatalogEntry {
  const AudioCatalogEntry({
    required this.dstPath,
    required this.r2Key,
    required this.sha256,
    required this.size,
  });

  final String dstPath;
  final String r2Key;
  final String sha256;
  final int size;

  factory AudioCatalogEntry.fromJson(Map<String, dynamic> json) =>
      AudioCatalogEntry(
        dstPath: (json['dst_path'] as String?) ?? '',
        r2Key: (json['r2_key'] as String?) ?? '',
        sha256: (json['sha256'] as String?) ?? '',
        size: (json['size'] as num?)?.toInt() ?? 0,
      );
}

class AudioCatalogManifest {
  const AudioCatalogManifest({
    required this.version,
    required this.legacyAlarms,
    required this.groups,
    this.bundles = const {},
  });

  final String version;
  final List<String> legacyAlarms;
  final Map<String, List<AudioCatalogEntry>> groups;
  final Map<String, AudioCatalogEntry> bundles;

  factory AudioCatalogManifest.fromJson(Map<String, dynamic> json) {
    final rawGroups = json['groups'];
    final parsedGroups = <String, List<AudioCatalogEntry>>{};
    if (rawGroups is Map) {
      rawGroups.forEach((k, v) {
        if (k is String && v is List) {
          parsedGroups[k] = v
              .whereType<Map>()
              .map((e) => AudioCatalogEntry.fromJson(Map<String, dynamic>.from(e)))
              .where((e) => e.dstPath.isNotEmpty && e.sha256.length == 64 && e.size > 0)
              .toList();
        }
      });
    }
    final rawBundles = json['bundles'];
    final parsedBundles = <String, AudioCatalogEntry>{};
    if (rawBundles is Map) {
      rawBundles.forEach((k, v) {
        if (k is String && v is Map) {
          final entry = AudioCatalogEntry.fromJson(Map<String, dynamic>.from(v));
          if (entry.dstPath.isNotEmpty && entry.sha256.length == 64 && entry.size > 0) {
            parsedBundles[k] = entry;
          }
        }
      });
    }
    final rawLegacy = json['legacy_alarms'];
    final legacy = rawLegacy is List
        ? rawLegacy.whereType<String>().where((s) => s.isNotEmpty).toList()
        : <String>[];
    return AudioCatalogManifest(
      version: (json['version'] as String?) ?? '',
      legacyAlarms: legacy,
      groups: parsedGroups,
      bundles: parsedBundles,
    );
  }
}

class AudioSyncProgress {
  const AudioSyncProgress({
    required this.done,
    required this.total,
    required this.synced,
    required this.skipped,
    required this.failed,
    required this.prunedCount,
    required this.currentLabel,
  });

  final int done;
  final int total;
  final int synced;
  final int skipped;
  final int failed;
  final int prunedCount;
  final String currentLabel;

  double get fraction => total <= 0 ? 0.0 : (done / total).clamp(0.0, 1.0);
}

typedef AudioRpcSender = Future<Map<String, dynamic>> Function(
  String cmd, {
  Map<String, dynamic>? params,
  Duration? timeout,
});
typedef ManifestFetcher = Future<AudioCatalogManifest> Function(String deviceId);
typedef CatalogStager = Future<Map<String, dynamic>> Function(
  String deviceId,
  String dstPath,
);

class AudioOtaSyncService {
  AudioOtaSyncService({
    Dio? dio,
    required AudioRpcSender sendRpc,
    ManifestFetcher? fetchManifestOverride,
    CatalogStager? stageOverride,
    this.retryDelay = const Duration(seconds: 3),
  })  : _dio = dio,
        _sendRpc = sendRpc,
        _fetchManifestOverride = fetchManifestOverride,
        _stageOverride = stageOverride;

  final Dio? _dio;
  final AudioRpcSender _sendRpc;
  final ManifestFetcher? _fetchManifestOverride;
  final CatalogStager? _stageOverride;
  final Duration retryDelay;

  Future<AudioCatalogManifest> fetchManifest(String deviceId) async {
    final override = _fetchManifestOverride;
    if (override != null) {
      return override(deviceId);
    }
    final dio = _dio;
    if (dio == null) {
      throw StateError('Dio client required for fetchManifest');
    }
    final res = await dio.get<Map<String, dynamic>>(
      '/api/v1/devices/$deviceId/audio-catalog/manifest',
    );
    final data = res.data ?? const {};
    if (data['ok'] != true) {
      throw StateError((data['error'] as String?) ?? 'Không tải được danh mục âm thanh');
    }
    return AudioCatalogManifest.fromJson(data);
  }

  Future<Map<String, dynamic>> _stage(String deviceId, String dstPath) async {
    final override = _stageOverride;
    if (override != null) {
      return override(deviceId, dstPath);
    }
    final dio = _dio;
    if (dio == null) {
      throw StateError('Dio client required for stage');
    }
    final res = await dio.post<Map<String, dynamic>>(
      '/api/v1/devices/$deviceId/audio-catalog/stage',
      data: {'dst_path': dstPath},
    );
    return res.data ?? const {};
  }

  Future<bool> _hashMatches(String dstPath, String expectedSha) async {
    try {
      final hashReply = await _sendRpc(
        'sd_hash',
        params: {'path': dstPath},
        timeout: const Duration(seconds: 20),
      );
      final remoteSha = (hashReply['data'] is Map)
          ? (hashReply['data']['sha256'] as String? ?? '')
          : '';
      return hashReply['ok'] == true && remoteSha == expectedSha;
    } catch (_) {
      return false;
    }
  }

  Future<AudioSyncProgress> syncGroups({
    required String deviceId,
    required List<String> groups,
    String? bundleKey,
    bool pruneLegacyAlarms = false,
    String? activatePack,
    bool setDefaultRingtones = false,
    int maxRetries = 2,
    void Function(AudioSyncProgress progress)? onProgress,
    bool Function()? isCancelled,
  }) async {
    final manifest = await fetchManifest(deviceId);
    final unique = <String, AudioCatalogEntry>{};
    for (final grp in groups) {
      final list = manifest.groups[grp] ?? const [];
      for (final entry in list) {
        unique[entry.dstPath] = entry;
      }
    }
    final entries = unique.values.toList()
      ..sort((a, b) => a.dstPath.compareTo(b.dstPath));

    var pruned = 0;
    if (pruneLegacyAlarms && manifest.legacyAlarms.isNotEmpty) {
      try {
        final lst = await _sendRpc(
          'sd_list',
          params: {'path': 'sounds/alarms', 'max_items': 160},
          timeout: const Duration(seconds: 20),
        );
        final items = (lst['data'] is Map && lst['data']['items'] is List)
            ? lst['data']['items'] as List
            : const [];
        final legacySet = manifest.legacyAlarms.toSet();
        for (final raw in items) {
          if (isCancelled?.call() == true) break;
          if (raw is Map && raw['dir'] != true) {
            final name = raw['name'] as String? ?? '';
            if (legacySet.contains(name)) {
              final del = await _sendRpc(
                'sd_delete',
                params: {'path': 'sounds/alarms/$name'},
                timeout: const Duration(seconds: 15),
              );
              if (del['ok'] == true) pruned++;
            }
          }
        }
      } catch (_) {
        // Non-fatal: continue syncing new files even if old listing fails.
      }
    }

    var done = 0;
    var synced = 0;
    var skipped = 0;
    var failed = 0;

    // Fast-path: 1-shot TLS .tar bundle extraction on firmware supporting sd_pull_bundle.
    final bundle = bundleKey != null ? manifest.bundles[bundleKey] : null;
    if (bundle != null && isCancelled?.call() != true) {
      onProgress?.call(AudioSyncProgress(
        done: 0,
        total: entries.length,
        synced: 0,
        skipped: 0,
        failed: 0,
        prunedCount: pruned,
        currentLabel: 'Đang tải gói nén 1 lượt...',
      ));
      try {
        final staged = await _stage(deviceId, bundle.dstPath);
        final fileId = staged['file_id'] as String? ?? '';
        if (staged['ok'] == true && fileId.isNotEmpty) {
          final pull = await _sendRpc(
            'sd_pull_bundle',
            params: {
              'file_id': fileId,
              'dst_path': bundle.dstPath,
              'sha256': bundle.sha256,
              'size': bundle.size,
            },
            timeout: const Duration(seconds: 120),
          );
          if (pull['ok'] == true) {
            synced = entries.length;
            done = entries.length;
          } else {
            final err = (pull['error'] as String? ?? '').toLowerCase();
            if (!err.contains('unsupported')) {
              // Non-compatibility bundle error still falls back cleanly to per-file sd_pull.
            }
          }
        }
      } catch (_) {
        // Older firmware or transient error -> fall back cleanly to per-file sd_pull.
      }
    }

    if (done == 0) {
      onProgress?.call(AudioSyncProgress(
        done: 0,
        total: entries.length,
        synced: 0,
        skipped: 0,
        failed: 0,
        prunedCount: pruned,
        currentLabel: 'Đang kiểm tra thẻ nhớ...',
      ));

      for (final entry in entries) {
        if (isCancelled?.call() == true) break;
        final shortName = entry.dstPath.split('/').last;
        onProgress?.call(AudioSyncProgress(
          done: done,
          total: entries.length,
          synced: synced,
          skipped: skipped,
          failed: failed,
          prunedCount: pruned,
          currentLabel: shortName,
        ));

        if (await _hashMatches(entry.dstPath, entry.sha256)) {
          skipped++;
          done++;
          continue;
        }

        var ok = false;
        for (var attempt = 0; attempt <= maxRetries; attempt++) {
          if (isCancelled?.call() == true) break;
          var shouldCheckHashBeforeRetry = false;
          try {
            final staged = await _stage(deviceId, entry.dstPath);
            final fileId = staged['file_id'] as String? ?? '';
            if (staged['ok'] == true && fileId.isNotEmpty) {
              final pull = await _sendRpc(
                'sd_pull',
                params: {
                  'file_id': fileId,
                  'dst_path': entry.dstPath,
                  'sha256': entry.sha256,
                  'size': entry.size,
                },
                timeout: const Duration(seconds: 45),
              );
              if (pull['ok'] == true) {
                ok = true;
                break;
              }
              final errMsg = (pull['error'] as String? ?? '').toLowerCase();
              if (errMsg.contains('in progress')) {
                shouldCheckHashBeforeRetry = true;
              }
            }
          } catch (_) {
            // Timeout or transient socket error: wait briefly & verify whether DB-001 finished writing.
            shouldCheckHashBeforeRetry = true;
          }

          if (shouldCheckHashBeforeRetry && attempt < maxRetries) {
            if (retryDelay > Duration.zero) {
              await Future<void>.delayed(retryDelay);
            }
            if (await _hashMatches(entry.dstPath, entry.sha256)) {
              ok = true;
              break;
            }
          }
        }

        if (ok) {
          synced++;
        } else {
          failed++;
        }
        done++;
      }
    }

    if (isCancelled?.call() != true) {
      try {
        await _sendRpc(
          'sd_rescan',
          params: {},
          timeout: const Duration(seconds: 20),
        );
      } catch (_) {}
      if (activatePack != null && activatePack.isNotEmpty && failed == 0) {
        try {
          await _sendRpc(
            'set_sound_pack',
            params: {'pack': activatePack},
            timeout: const Duration(seconds: 15),
          );
        } catch (_) {}
      }
      if (setDefaultRingtones && failed == 0) {
        try {
          await _sendRpc(
            'alarm',
            params: {
              'action': 'set_sound_config',
              'alarm_sound': 'alarms/apple_reflection_glow.ogg',
              'notify_sound': 'notify/ios_tri_glass.ogg',
            },
            timeout: const Duration(seconds: 15),
          );
        } catch (_) {}
      }
    }

    final summary = AudioSyncProgress(
      done: done,
      total: entries.length,
      synced: synced,
      skipped: skipped,
      failed: failed,
      prunedCount: pruned,
      currentLabel: failed == 0 ? 'Hoàn tất' : 'Hoàn tất ($failed lỗi)',
    );
    onProgress?.call(summary);
    return summary;
  }
}
