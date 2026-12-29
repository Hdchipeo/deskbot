import 'package:dio/dio.dart';
import 'package:flutter/services.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../features/auth/auth_controller.dart';
import '../../features/memory_mcp/memory_controller.dart';
import '../../features/pairing/device_controller.dart';
import '../../features/phone_bridge/phone_bridge_controller.dart';
import '../../features/scenarios/scenarios_controller.dart';
import '../../features/scheduler/schedule_controller.dart';
import '../../features/voice_chat/voice_chat_controller.dart';
import '../config/app_config.dart';
import '../network/api_client.dart';
import '../network/ws_client.dart';
import '../storage/token_storage.dart';

final tokenStorageProvider = Provider<TokenStorage>((ref) => TokenStorage());

/// Active bottom-navigation tab index shared by `NemoShellScreen` and discovery cards.
final shellTabIndexProvider = StateProvider<int>((ref) => 0);

final Provider<NemoApiClient> apiClientProvider =
    Provider<NemoApiClient>((ref) {
  final storage = ref.watch(tokenStorageProvider);
  final refreshDio = Dio(BaseOptions(
      baseUrl: AppConfig.apiBaseUrl,
      connectTimeout: AppConfig.connectTimeout,
      receiveTimeout: AppConfig.receiveTimeout));

  return NemoApiClient(
    readAccessToken: storage.readAccessToken,
    refreshAccessToken: () async {
      final rt = await storage.readRefreshToken();
      if (rt == null || rt.isEmpty) return null;
      try {
        final resp = await refreshDio.post<Map<String, dynamic>>(
          '/api/v1/auth/refresh',
          data: {'refresh_token': rt},
        );
        final access = resp.data?['access_token'] as String? ?? '';
        final nextRt = resp.data?['refresh_token'] as String? ?? '';
        if (access.isEmpty || nextRt.isEmpty) return null;
        if (await storage.readRefreshToken() != rt) return null;
        await storage.saveSession(accessToken: access, refreshToken: nextRt);
        return access;
      } on DioException catch (error) {
        if (error.response?.statusCode == 401 &&
            await storage.readRefreshToken() == rt) {
          await storage.clearAll();
          ref.read(authControllerProvider.notifier).expireSession();
        }
        return null;
      } catch (_) {
        return null;
      }
    },
  );
});

final wsClientProvider = Provider<NemoWsClient>((ref) {
  final api = ref.watch(apiClientProvider);
  ref.watch(authControllerProvider.select((a) => a.user?.id));
  final client = NemoWsClient(
    readAccessToken: api.freshToken,
    refreshAccessToken: api.refreshToken,
  );
  ref.onDispose(() {
    client.dispose();
  });
  return client;
});

final authControllerProvider =
    StateNotifierProvider<AuthController, AuthState>((ref) {
  return AuthController(
    api: ref.watch(apiClientProvider),
    storage: ref.watch(tokenStorageProvider),
  );
});

final deviceControllerProvider =
    StateNotifierProvider<DeviceController, DeviceState>((ref) {
  final auth = ref.watch(authControllerProvider);
  final ctrl = DeviceController(
    userId: auth.user?.id ?? '',
    api: ref.watch(apiClientProvider),
    ws: ref.watch(wsClientProvider),
    storage: ref.watch(tokenStorageProvider),
  );
  if (auth.status == AuthStatus.authenticated) {
    ctrl.loadDevices();
  }
  return ctrl;
});

final scenariosControllerProvider =
    StateNotifierProvider<ScenariosController, ScenariosState>((ref) {
  final deviceId =
      ref.watch(deviceControllerProvider.select((s) => s.activeDeviceId));
  return ScenariosController(
    deviceCtrl: ref.watch(deviceControllerProvider.notifier),
    boundDeviceId: deviceId,
  );
});

typedef CalendarEventReader = Future<List<Map<String, dynamic>>> Function(
  bool reminders,
);

/// Injectable platform calendar/reminder reader for unit & widget testing.
final calendarReaderProvider = Provider<CalendarEventReader>((ref) {
  return (bool reminders) async {
    const channel = MethodChannel('store.chotdiy.nemo/phone_bridge');
    final raw = await channel
        .invokeListMethod<dynamic>('readCalendar', {'reminders': reminders});
    return (raw ?? const [])
        .whereType<Map>()
        .map((item) => Map<String, dynamic>.from(item))
        .toList();
  };
});

final scheduleControllerProvider =
    StateNotifierProvider<ScheduleController, ScheduleState>((ref) {
  ref.watch(deviceControllerProvider.select((s) => s.activeDeviceId));
  return ScheduleController(
    api: ref.watch(apiClientProvider),
    deviceCtrl: ref.watch(deviceControllerProvider.notifier),
  );
});

final memoryControllerProvider =
    StateNotifierProvider<MemoryController, MemoryState>((ref) {
  ref.watch(deviceControllerProvider.select((s) => s.activeDeviceId));
  return MemoryController(
    api: ref.watch(apiClientProvider),
    deviceCtrl: ref.watch(deviceControllerProvider.notifier),
  );
});

final phoneBridgeControllerProvider =
    StateNotifierProvider<PhoneBridgeController, PhoneBridgeState>((ref) {
  ref.watch(deviceControllerProvider.select((s) => s.activeDeviceId));
  return PhoneBridgeController(
    storage: ref.watch(tokenStorageProvider),
    ws: ref.watch(wsClientProvider),
    deviceCtrl: ref.watch(deviceControllerProvider.notifier),
  );
});

final voiceChatControllerProvider =
    StateNotifierProvider<VoiceChatController, VoiceChatState>((ref) {
  final deviceId =
      ref.watch(deviceControllerProvider.select((s) => s.activeDeviceId)) ?? '';
  return VoiceChatController(
    deviceId: deviceId,
    api: ref.watch(apiClientProvider),
    ws: ref.watch(wsClientProvider),
  );
});
