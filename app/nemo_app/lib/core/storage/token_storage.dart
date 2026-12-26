import 'dart:convert';

import 'package:flutter_secure_storage/flutter_secure_storage.dart';

/// Encrypted storage for JWT access/refresh tokens and active device selection.
class TokenStorage {
  TokenStorage({FlutterSecureStorage? storage})
      : _storage = storage ?? const FlutterSecureStorage();

  static const _keySession = 'nemo_session_v2';
  static const _keyAccess = 'nemo_access_token';
  static const _keyRefresh = 'nemo_refresh_token';
  static const _keyDeviceId = 'nemo_active_device_id';

  final FlutterSecureStorage _storage;

  Future<String?> _readToken(String field, String legacyKey) async {
    final raw = await _storage.read(key: _keySession);
    if (raw == null) return _storage.read(key: legacyKey);
    try {
      return (jsonDecode(raw) as Map)[field] as String?;
    } catch (_) {
      return null;
    }
  }

  Future<String?> readAccessToken() => _readToken('access', _keyAccess);
  Future<String?> readRefreshToken() => _readToken('refresh', _keyRefresh);
  Future<String?> readActiveDeviceId(String user) =>
      _storage.read(key: '${_keyDeviceId}_$user');

  Future<void> saveSession({
    required String accessToken,
    required String refreshToken,
  }) async {
    // Persist the rotated token pair in one keychain operation.
    await _storage.write(
        key: _keySession,
        value: jsonEncode({'access': accessToken, 'refresh': refreshToken}));
    await _storage.delete(key: _keyAccess);
    await _storage.delete(key: _keyRefresh);
  }

  Future<Map<String, dynamic>?> readBridgeSettings(
      String user, String device) async {
    final raw = await _storage.read(key: 'nemo_bridge_${user}_$device');
    try {
      return raw == null
          ? null
          : Map<String, dynamic>.from(jsonDecode(raw) as Map);
    } catch (_) {
      return null;
    }
  }

  Future<void> saveBridgeSettings(
          String user, String device, Map<String, dynamic> values) =>
      _storage.write(
          key: 'nemo_bridge_${user}_$device', value: jsonEncode(values));

  Future<void> saveActiveDeviceId(String user, String? deviceId) async {
    if (deviceId == null || deviceId.isEmpty) {
      await _storage.delete(key: '${_keyDeviceId}_$user');
    } else {
      await _storage.write(key: '${_keyDeviceId}_$user', value: deviceId);
    }
  }

  Future<void> clearAll() async {
    await _storage.delete(key: _keySession);
    await _storage.delete(key: _keyAccess);
    await _storage.delete(key: _keyRefresh);
    await _storage.delete(key: _keyDeviceId);
  }
}
