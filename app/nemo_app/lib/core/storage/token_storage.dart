import 'package:flutter_secure_storage/flutter_secure_storage.dart';

/// Encrypted storage for JWT access/refresh tokens and active device selection.
class TokenStorage {
  TokenStorage({FlutterSecureStorage? storage})
      : _storage = storage ?? const FlutterSecureStorage();

  static const _keyAccess = 'nemo_access_token';
  static const _keyRefresh = 'nemo_refresh_token';
  static const _keyDeviceId = 'nemo_active_device_id';

  final FlutterSecureStorage _storage;

  Future<String?> readAccessToken() => _storage.read(key: _keyAccess);
  Future<String?> readRefreshToken() => _storage.read(key: _keyRefresh);
  Future<String?> readActiveDeviceId(String user) =>
      _storage.read(key: '${_keyDeviceId}_$user');

  Future<void> saveSession({
    required String accessToken,
    required String refreshToken,
  }) async {
    await _storage.write(key: _keyAccess, value: accessToken);
    await _storage.write(key: _keyRefresh, value: refreshToken);
  }

  Future<void> saveActiveDeviceId(String user, String? deviceId) async {
    if (deviceId == null || deviceId.isEmpty) {
      await _storage.delete(key: '${_keyDeviceId}_$user');
    } else {
      await _storage.write(key: '${_keyDeviceId}_$user', value: deviceId);
    }
  }

  Future<void> clearAll() async {
    await _storage.delete(key: _keyAccess);
    await _storage.delete(key: _keyRefresh);
    await _storage.delete(key: _keyDeviceId);
  }
}
