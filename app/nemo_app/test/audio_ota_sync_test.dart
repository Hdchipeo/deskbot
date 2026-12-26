import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/services/audio_ota_sync.dart';

void main() {
  final sha1 = 'a' * 64;
  final sha2 = 'b' * 64;
  final shaBundle = 'c' * 64;

  AudioCatalogManifest sampleManifest({bool withBundle = false}) =>
      AudioCatalogManifest.fromJson({
        'version': '2026.12.24-v1',
        'legacy_alarms': ['sunrise_harp.ogg', 'old_bell.ogg'],
        'groups': {
          'alarms': [
            {
              'dst_path': 'sounds/alarms/apple_reflection_glow.ogg',
              'r2_key': 'catalog/audio/v1/sounds/alarms/apple_reflection_glow.ogg',
              'sha256': sha1,
              'size': 1234,
            },
            {
              'dst_path': 'sounds/alarms/samsung_horizon_dawn.ogg',
              'r2_key': 'catalog/audio/v1/sounds/alarms/samsung_horizon_dawn.ogg',
              'sha256': sha2,
              'size': 5678,
            },
          ],
          'nemo_cyber_future': [
            {
              'dst_path': 'sounds/packs/nemo_cyber_future/boot_greeting_01.ogg',
              'r2_key':
                  'catalog/audio/v1/sounds/packs/nemo_cyber_future/boot_greeting_01.ogg',
              'sha256': sha2,
              'size': 999,
            },
          ],
        },
        if (withBundle)
          'bundles': {
            'ringtones': {
              'dst_path': 'sounds/bundles/ringtones.tar',
              'r2_key': 'catalog/audio/v1/sounds/bundles/ringtones.tar',
              'sha256': shaBundle,
              'size': 200000,
            },
          },
      });

  test('syncGroups skips matching SHA-256, pulls missing files with 45s timeout, prunes legacy alarms, and finalizes', () async {
    final rpcLog = <String>[];
    final staged = <String>[];
    Duration? pullTimeout;

    final service = AudioOtaSyncService(
      retryDelay: Duration.zero,
      fetchManifestOverride: (_) async => sampleManifest(),
      stageOverride: (_, dstPath) async {
        staged.add(dstPath);
        return {'ok': true, 'file_id': '0123456789abcdef'};
      },
      sendRpc: (cmd, {params, timeout}) async {
        rpcLog.add('$cmd:${params?['path'] ?? params?['dst_path'] ?? params?['pack'] ?? ''}');
        if (cmd == 'sd_list') {
          return {
            'ok': true,
            'data': {
              'items': [
                {'name': 'sunrise_harp.ogg', 'dir': false, 'size': 100},
                {'name': 'keep_me.ogg', 'dir': false, 'size': 100},
              ],
            },
          };
        }
        if (cmd == 'sd_hash') {
          if (params?['path'] == 'sounds/alarms/apple_reflection_glow.ogg') {
            return {'ok': true, 'data': {'sha256': sha1}};
          }
          return {'ok': false, 'error': 'File not found'};
        }
        if (cmd == 'sd_pull') {
          pullTimeout = timeout;
        }
        return {'ok': true, 'data': {'ok': true}};
      },
    );

    final progress = await service.syncGroups(
      deviceId: 'deskbot-01',
      groups: ['alarms'],
      pruneLegacyAlarms: true,
      setDefaultRingtones: true,
    );

    expect(progress.total, 2);
    expect(progress.skipped, 1);
    expect(progress.synced, 1);
    expect(progress.failed, 0);
    expect(progress.prunedCount, 1);
    expect(pullTimeout, const Duration(seconds: 45));
    expect(staged, ['sounds/alarms/samsung_horizon_dawn.ogg']);
    expect(rpcLog, contains('sd_delete:sounds/alarms/sunrise_harp.ogg'));
    expect(rpcLog, isNot(contains('sd_delete:sounds/alarms/keep_me.ogg')));
    expect(rpcLog, contains('sd_rescan:'));
    expect(rpcLog.any((e) => e.startsWith('alarm:')), isTrue);
  });

  test('syncGroups uses 1-shot sd_pull_bundle fast-path with 120s timeout', () async {
    final rpcLog = <String>[];
    final staged = <String>[];
    Duration? bundleTimeout;

    final service = AudioOtaSyncService(
      retryDelay: Duration.zero,
      fetchManifestOverride: (_) async => sampleManifest(withBundle: true),
      stageOverride: (_, dstPath) async {
        staged.add(dstPath);
        return {'ok': true, 'file_id': 'bundle0123456789'};
      },
      sendRpc: (cmd, {params, timeout}) async {
        rpcLog.add(cmd);
        if (cmd == 'sd_pull_bundle') {
          bundleTimeout = timeout;
          return {'ok': true, 'data': {'ok': true, 'extracted': 2}};
        }
        return {'ok': true, 'data': {'ok': true}};
      },
    );

    final progress = await service.syncGroups(
      deviceId: 'deskbot-01',
      groups: ['alarms'],
      bundleKey: 'ringtones',
      activatePack: 'nemo_cyber_future',
    );

    expect(progress.synced, 2);
    expect(progress.failed, 0);
    expect(staged, ['sounds/bundles/ringtones.tar']);
    expect(bundleTimeout, const Duration(seconds: 120));
    expect(rpcLog, isNot(contains('sd_pull')));
    expect(rpcLog, contains('sd_rescan'));
    expect(rpcLog, contains('set_sound_pack'));
  });

  test('syncGroups falls back from unsupported sd_pull_bundle and recovers via sd_hash after write-in-progress', () async {
    var stageCount = 0;
    var hashCallsForSecond = 0;

    final service = AudioOtaSyncService(
      retryDelay: Duration.zero,
      fetchManifestOverride: (_) async => sampleManifest(withBundle: true),
      stageOverride: (_, dstPath) async {
        stageCount++;
        return {'ok': true, 'file_id': 'fid0123456789abc'};
      },
      sendRpc: (cmd, {params, timeout}) async {
        if (cmd == 'sd_pull_bundle') {
          return {'ok': false, 'error': 'Unsupported RPC'};
        }
        if (cmd == 'sd_hash') {
          if (params?['path'] == 'sounds/alarms/apple_reflection_glow.ogg') {
            return {'ok': true, 'data': {'sha256': sha1}};
          }
          hashCallsForSecond++;
          if (hashCallsForSecond >= 2) {
            return {'ok': true, 'data': {'sha256': sha2}};
          }
          return {'ok': false, 'error': 'missing'};
        }
        if (cmd == 'sd_pull') {
          return {'ok': false, 'error': 'SD write in progress'};
        }
        return {'ok': true, 'data': {'ok': true}};
      },
    );

    final progress = await service.syncGroups(
      deviceId: 'deskbot-01',
      groups: ['alarms'],
      bundleKey: 'ringtones',
    );

    expect(progress.skipped, 1);
    expect(progress.synced, 1);
    expect(progress.failed, 0);
    // 1 bundle stage + 1 single-file stage (no redundant re-stage after hash matched!)
    expect(stageCount, 2);
  });

  test('syncGroups supports cancellation and activates pack only on full success', () async {
    var calls = 0;
    final rpcLog = <String>[];
    final service = AudioOtaSyncService(
      retryDelay: Duration.zero,
      fetchManifestOverride: (_) async => sampleManifest(),
      stageOverride: (_, __) async => {'ok': true, 'file_id': '0123456789abcdef'},
      sendRpc: (cmd, {params, timeout}) async {
        rpcLog.add(cmd);
        if (cmd == 'sd_hash') return {'ok': false};
        if (cmd == 'sd_pull') {
          calls++;
          return {'ok': true};
        }
        return {'ok': true};
      },
    );

    final progress = await service.syncGroups(
      deviceId: 'deskbot-01',
      groups: ['alarms'],
      activatePack: 'nemo_cyber_future',
      isCancelled: () => calls >= 1,
    );

    expect(progress.done, 1);
    expect(progress.synced, 1);
    expect(rpcLog, isNot(contains('set_sound_pack')));
  });
}
