import 'dart:async';

import 'package:flutter/foundation.dart';
import 'package:flutter/services.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/models/nemo_models.dart';
import '../../core/network/ws_client.dart';
import '../../core/storage/token_storage.dart';
import '../pairing/device_controller.dart';

class PhoneBridgeState {
  const PhoneBridgeState({
    this.notifyEnabled = false,
    this.hideOtp = true,
    this.mediaSyncEnabled = false,
    this.allowedApps = const {
      'facebook',
      'messenger',
      'zalo',
      'telegram',
      'instagram',
      'tiktok',
      'gmail',
      'sms',
      'phone',
    },
    this.lastNotification,
    this.lastMedia,
    this.lastControlAction,
  });

  final bool notifyEnabled;
  final bool hideOtp;
  final bool mediaSyncEnabled;
  final Set<String> allowedApps;
  final NotifyPayload? lastNotification;
  final MediaSyncPayload? lastMedia;
  final String? lastControlAction;

  PhoneBridgeState copyWith({
    bool? notifyEnabled,
    bool? hideOtp,
    bool? mediaSyncEnabled,
    Set<String>? allowedApps,
    NotifyPayload? lastNotification,
    MediaSyncPayload? lastMedia,
    String? lastControlAction,
  }) =>
      PhoneBridgeState(
        notifyEnabled: notifyEnabled ?? this.notifyEnabled,
        hideOtp: hideOtp ?? this.hideOtp,
        mediaSyncEnabled: mediaSyncEnabled ?? this.mediaSyncEnabled,
        allowedApps: allowedApps ?? this.allowedApps,
        lastNotification: lastNotification ?? this.lastNotification,
        lastMedia: lastMedia ?? this.lastMedia,
        lastControlAction: lastControlAction ?? this.lastControlAction,
      );
}

class PhoneBridgeController extends StateNotifier<PhoneBridgeState> {
  PhoneBridgeController({
    required NemoWsClient ws,
    required DeviceController deviceCtrl,
    TokenStorage? storage,
  })  : _ws = ws,
        _deviceCtrl = deviceCtrl,
        _boundId = deviceCtrl.selectedId,
        _storage = storage,
        super(const PhoneBridgeState()) {
    _restoreNativeSettings();
    _wsEventSub = _ws.events.listen(_onWsEvent);
    if (!kIsWeb) {
      _nativeEventSub = _nativeEventChannel.receiveBroadcastStream().listen(
            _onNativeEvent,
            onError: (_) {},
          );
    }
  }

  static const MethodChannel _methodChannel =
      MethodChannel('store.chotdiy.nemo/phone_bridge');
  static const EventChannel _nativeEventChannel =
      EventChannel('store.chotdiy.nemo/phone_events');

  final NemoWsClient _ws;
  final DeviceController _deviceCtrl;
  final String? _boundId;
  final TokenStorage? _storage;
  bool _settingsEdited = false;

  Future<void> _restoreNativeSettings() async {
    try {
      if (_boundId != null && _storage != null) {
        final data =
            await _storage.readBridgeSettings(_deviceCtrl.userId, _boundId);
        if (!_current || _settingsEdited) return;
        if (data != null)
          state = state.copyWith(
            notifyEnabled: data['notify'] == true,
            hideOtp: data['hide_otp'] != false,
            mediaSyncEnabled: data['media'] == true,
            allowedApps: data['apps'] is List
                ? (data['apps'] as List).whereType<String>().toSet()
                : null,
          );
      }
    } catch (_) {}
    if (_current) await _syncNativeSettings();
  }

  void _saveNativeSettings() {
    _settingsEdited = true;
    if (_current && _storage != null) {
      unawaited(_storage.saveBridgeSettings(_deviceCtrl.userId, _boundId!, {
        'notify': state.notifyEnabled,
        'hide_otp': state.hideOtp,
        'media': state.mediaSyncEnabled,
        'apps': state.allowedApps.toList(),
      }).catchError((_) {}));
    }
    _syncNativeSettings();
  }

  bool get _current =>
      mounted && _boundId != null && _boundId == _deviceCtrl.selectedId;
  StreamSubscription<Map<String, dynamic>>? _wsEventSub;
  StreamSubscription<dynamic>? _nativeEventSub;

  void setNotifyEnabled(bool enabled) {
    state = state.copyWith(notifyEnabled: enabled);
    _saveNativeSettings();
  }

  void setHideOtp(bool hide) {
    state = state.copyWith(hideOtp: hide);
    _saveNativeSettings();
    setBleIosConfig(hideOtp: hide);
  }

  void setMediaSyncEnabled(bool enabled) {
    state = state.copyWith(mediaSyncEnabled: enabled);
    _saveNativeSettings();
  }

  void toggleApp(String appId, bool enabled) {
    final next = Set<String>.from(state.allowedApps);
    if (enabled) {
      next.add(appId);
    } else {
      next.remove(appId);
    }
    state = state.copyWith(allowedApps: next);
    _saveNativeSettings();
  }

  Future<void> openAndroidNotificationAccess() async {
    try {
      await _methodChannel.invokeMethod<void>('openNotificationSettings');
    } catch (_) {}
  }

  Future<void> openIosBluetoothSettings() async {
    try {
      await _methodChannel.invokeMethod<void>('openBluetoothSettings');
    } catch (_) {}
  }

  Future<bool> setBleIosConfig({
    bool? enabled,
    bool? hideOtp,
    bool? clearBonds,
  }) async {
    if (!_current) return false;
    final params = <String, dynamic>{};
    if (enabled != null) params['enabled'] = enabled;
    if (hideOtp != null) params['hide_otp'] = hideOtp;
    if (clearBonds != null) params['clear_bonds'] = clearBonds;
    if (params.isEmpty) return false;
    try {
      final reply = await _deviceCtrl.sendRpc('set_ble_ios', params: params);
      if (reply['ok'] != true || !_current) return false;
      await _deviceCtrl.refreshStatus();
      return true;
    } catch (_) {
      return false;
    }
  }

  Future<void> _syncNativeSettings() async {
    try {
      await _methodChannel.invokeMethod<void>('configureBridge', {
        'notify_enabled': state.notifyEnabled,
        'hide_otp': state.hideOtp,
        'media_sync_enabled': state.mediaSyncEnabled,
        'allowed_apps': state.allowedApps.toList(),
      });
    } catch (_) {}
  }

  void _onNativeEvent(dynamic raw) {
    if (!_current || raw is! Map) return;
    final map = Map<String, dynamic>.from(raw);
    final kind = map['kind'] as String? ?? '';
    if (kind == 'notification' && state.notifyEnabled) {
      final appId = map['app_id'] as String? ?? 'generic';
      if (!state.allowedApps.contains(appId)) return;
      final payload = NotifyPayload(
        appId: appId,
        sender: map['sender'] as String? ?? '',
        body: map['body'] as String? ?? '',
        tsMs: (map['ts_ms'] as num?)?.toInt() ??
            DateTime.now().millisecondsSinceEpoch,
      );
      pushNotification(payload);
    } else if (kind == 'media' && state.mediaSyncEnabled) {
      final payload = MediaSyncPayload(
        state: map['state'] as String? ?? 'stopped',
        source: map['source'] as String? ?? 'MUSIC',
        title: map['title'] as String? ?? '',
        artist: map['artist'] as String? ?? '',
        durationMs: (map['duration_ms'] as num?)?.toInt() ?? 0,
        positionMs: (map['position_ms'] as num?)?.toInt() ?? 0,
        tsMs: (map['ts_ms'] as num?)?.toInt() ??
            DateTime.now().millisecondsSinceEpoch,
        accentRgb: map['accent_rgb'] as String? ?? '0x1DB954',
      );
      pushMediaSync(payload, extra: {
        if (map['album'] is String) 'album': map['album'],
        if (map['cover565'] is String) 'cover565': map['cover565'],
        if (map['rate'] is num) 'rate': map['rate'],
        if (map['heartbeat'] == true) 'heartbeat': true,
      });
    }
  }

  Future<void> _onWsEvent(Map<String, dynamic> ev) async {
    if (!_current || !state.mediaSyncEnabled || _ws.deviceId != _boundId) {
      return;
    }
    if (ev['type'] == 'device_event' && ev['event'] == 'phone_media_control') {
      final params = ev['params'];
      final action =
          (params is Map ? params['action'] : null)?.toString() ?? '';
      if (action.isEmpty) return;
      state = state.copyWith(lastControlAction: action);
      try {
        await _methodChannel
            .invokeMethod<void>('mediaControl', {'action': action});
      } catch (_) {}
    }
  }

  Future<void> pushNotification(NotifyPayload payload) async {
    if (!_current || !state.notifyEnabled) return;
    state = state.copyWith(lastNotification: payload);
    try {
      await _deviceCtrl.sendRpc('push_notification',
          params: payload.toRpcParams());
    } catch (_) {}
  }

  Future<void> pushMediaSync(MediaSyncPayload payload,
      {Map<String, dynamic> extra = const {}}) async {
    if (!_current || !state.mediaSyncEnabled) return;
    state = state.copyWith(lastMedia: payload);
    try {
      await _deviceCtrl.sendRpc('phone_media_sync',
          params: {...payload.toRpcParams(), ...extra});
    } catch (_) {}
  }

  @override
  void dispose() {
    _wsEventSub?.cancel();
    _nativeEventSub?.cancel();
    super.dispose();
  }
}
