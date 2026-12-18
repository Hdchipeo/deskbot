import 'package:dio/dio.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/models/nemo_models.dart';
import '../../core/network/api_client.dart';
import '../../core/storage/token_storage.dart';

enum AuthStatus { unknown, unauthenticated, authenticated }

class AuthState {
  const AuthState({
    this.status = AuthStatus.unknown,
    this.user,
    this.busy = false,
    this.error,
  });

  final AuthStatus status;
  final NemoUser? user;
  final bool busy;
  final String? error;

  AuthState copyWith({
    AuthStatus? status,
    NemoUser? user,
    bool? busy,
    String? error,
  }) =>
      AuthState(
        status: status ?? this.status,
        user: user ?? this.user,
        busy: busy ?? this.busy,
        error: error,
      );
}

class AuthController extends StateNotifier<AuthState> {
  AuthController({
    required NemoApiClient api,
    required TokenStorage storage,
  })  : _api = api,
        _storage = storage,
        super(const AuthState()) {
    restoreSession();
  }

  final NemoApiClient _api;
  final TokenStorage _storage;

  bool _restoring = false;
  Future<void> restoreSession() async {
    if (_restoring || state.status != AuthStatus.unknown) return;
    _restoring = true;
    try {
      await _restore();
    } catch (_) {
      if (mounted)
        state = const AuthState(
            error: 'Chưa thể đọc phiên đăng nhập. Hãy thử lại.');
    } finally {
      _restoring = false;
    }
  }

  Future<void> _restore() async {
    final access = await _storage.readAccessToken();
    final refresh = await _storage.readRefreshToken();
    if ((access == null || access.isEmpty) &&
        (refresh == null || refresh.isEmpty)) {
      state = const AuthState(status: AuthStatus.unauthenticated);
      return;
    }
    try {
      final resp = await _api.raw.get<Map<String, dynamic>>('/api/v1/auth/me');
      final userJson = resp.data?['user'] as Map<String, dynamic>?;
      if (!mounted) return;
      if (userJson != null) {
        state = AuthState(
          status: AuthStatus.authenticated,
          user: NemoUser.fromJson(userJson),
        );
        return;
      }
    } on DioException catch (error) {
      if (!mounted) return;
      if (error.response?.statusCode == 404) {
        await _storage.clearAll();
        if (mounted) expireSession();
        return;
      }
      if (await _storage.readRefreshToken() != null) {
        state = const AuthState(
            error: 'Mất kết nối. Thử lại để tiếp tục phiên đăng nhập.');
        return;
      }
    } catch (_) {
      if (mounted)
        state = const AuthState(error: 'Chưa thể khôi phục phiên đăng nhập.');
      return;
    }
    if (mounted) state = const AuthState(status: AuthStatus.unauthenticated);
  }

  Future<bool> login({required String email, required String password}) async {
    state = state.copyWith(busy: true, error: null);
    try {
      final resp = await _api.raw.post<Map<String, dynamic>>(
        '/api/v1/auth/login',
        data: {'email': email.trim(), 'password': password},
      );
      return await _consumeAuthResponse(resp.data);
    } on DioException catch (e) {
      final msg = _extractError(e, 'Đăng nhập thất bại');
      state = state.copyWith(busy: false, error: msg);
      return false;
    }
  }

  Future<bool> register({
    required String email,
    required String password,
    required String displayName,
  }) async {
    state = state.copyWith(busy: true, error: null);
    try {
      final resp = await _api.raw.post<Map<String, dynamic>>(
        '/api/v1/auth/register',
        data: {
          'email': email.trim(),
          'password': password,
          'display_name': displayName.trim(),
        },
      );
      return await _consumeAuthResponse(resp.data);
    } on DioException catch (e) {
      final msg = _extractError(e, 'Đăng ký thất bại');
      state = state.copyWith(busy: false, error: msg);
      return false;
    }
  }

  Future<bool> _consumeAuthResponse(Map<String, dynamic>? data) async {
    final access = data?['access_token'] as String? ?? '';
    final refresh = data?['refresh_token'] as String? ?? '';
    final userMap = data?['user'] as Map<String, dynamic>?;
    if (access.isEmpty || refresh.isEmpty || userMap == null) {
      state =
          state.copyWith(busy: false, error: 'Phản hồi máy chủ không hợp lệ');
      return false;
    }
    await _storage.saveSession(accessToken: access, refreshToken: refresh);
    state = AuthState(
      status: AuthStatus.authenticated,
      user: NemoUser.fromJson(userMap),
    );
    return true;
  }

  Future<void> deleteAccount(String password) async {
    final response = await _api.raw.post<Map<String, dynamic>>(
      '/api/v1/account/delete',
      data: {'password': password, 'confirm': 'DELETE'},
    );
    if (response.data?['ok'] != true) throw StateError('Delete failed');
    await _storage.clearAll();
    state = const AuthState(status: AuthStatus.unauthenticated);
  }

  void expireSession() {
    if (mounted) state = const AuthState(status: AuthStatus.unauthenticated);
  }

  Future<void> logout() async {
    final refresh = await _storage.readRefreshToken();
    await _storage.clearAll();
    state = const AuthState(status: AuthStatus.unauthenticated);
    try {
      if (refresh != null && refresh.isNotEmpty) {
        await _api.raw.post<void>(
          '/api/v1/auth/logout',
          data: {'refresh_token': refresh},
        );
      }
    } catch (_) {
      // Clear local session regardless of network errors.
    }
  }

  String _extractError(DioException e, String fallback) {
    final data = e.response?.data;
    if (data is Map<String, dynamic> && data['error'] is String) {
      return data['error'] as String;
    }
    return fallback;
  }
}
