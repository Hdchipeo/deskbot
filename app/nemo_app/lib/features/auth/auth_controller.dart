import 'package:dio/dio.dart';
import 'package:flutter/foundation.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/config/app_config.dart';
import '../../core/models/nemo_models.dart';
import '../../core/network/api_client.dart';
import '../../core/storage/token_storage.dart';
import 'web_oauth_helper_stub.dart'
    if (dart.library.js_interop) 'web_oauth_helper_web.dart';

enum AuthStatus { unknown, unauthenticated, authenticated }

class AuthState {
  const AuthState({
    this.status = AuthStatus.unknown,
    this.user,
    this.busy = false,
    this.error,
    this.googleEnabled = true,
  });

  final AuthStatus status;
  final NemoUser? user;
  final bool busy;
  final String? error;
  final bool googleEnabled;

  AuthState copyWith({
    AuthStatus? status,
    NemoUser? user,
    bool? busy,
    String? error,
    bool? googleEnabled,
  }) =>
      AuthState(
        status: status ?? this.status,
        user: user ?? this.user,
        busy: busy ?? this.busy,
        error: error,
        googleEnabled: googleEnabled ?? this.googleEnabled,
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
    if (kIsWeb) {
      final oauth = readWebOAuthParams();
      if (oauth.code != null) {
        clearWebOAuthParams();
        await exchangeGoogleCode(oauth.code!);
        return;
      }
      if (oauth.error != null) {
        clearWebOAuthParams();
        state = AuthState(
          status: AuthStatus.unauthenticated,
          error: _mapGoogleOAuthError(oauth.error!),
          googleEnabled: state.googleEnabled,
        );
        return;
      }
    }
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

  Future<void> loadProviders() async {
    try {
      final resp =
          await _api.raw.get<Map<String, dynamic>>('/api/v1/auth/providers');
      final google = resp.data?['google'];
      if (mounted && google is Map && google['enabled'] is bool) {
        state = state.copyWith(googleEnabled: google['enabled'] as bool);
      }
    } catch (_) {
      // Non-fatal: keep UI responsive even before provider probe returns.
    }
  }

  String _mapGoogleOAuthError(String code) {
    switch (code) {
      case 'google_not_configured':
        return 'Đăng nhập Google đang được cấu hình trên máy chủ. Vui lòng tạm dùng Email & Mật khẩu.';
      case 'cancelled':
        return 'Bạn đã hủy đăng nhập bằng Google.';
      case 'invalid_state':
        return 'Phiên xác thực Google không hợp lệ hoặc đã hết hạn. Vui lòng thử lại.';
      case 'invalid_google_token':
        return 'Không xác minh được tài khoản Google. Vui lòng thử lại.';
      default:
        return 'Không thể đăng nhập bằng Google lúc này. Vui lòng thử lại.';
    }
  }

  Future<bool> startGoogleAuth() async {
    state = state.copyWith(busy: true, error: null);
    if (!kIsWeb) {
      state = state.copyWith(
        busy: false,
        error:
            'Đăng nhập Google hiện hỗ trợ trực tiếp trên bản Web (nemo.chotdiy.store).',
      );
      return false;
    }
    if (!state.googleEnabled) {
      state = state.copyWith(
        busy: false,
        error: _mapGoogleOAuthError('google_not_configured'),
      );
      return false;
    }
    final startUrl =
        '${AppConfig.resolvedApiBaseUrl}/api/v1/auth/google/start?return_to=${Uri.encodeQueryComponent(AppConfig.webMount)}';
    final ok = redirectWebToUrl(startUrl);
    if (!ok) {
      state = state.copyWith(
        busy: false,
        error: 'Không mở được trang đăng nhập Google.',
      );
    }
    return ok;
  }

  Future<bool> exchangeGoogleCode(String code) async {
    state = state.copyWith(busy: true, error: null);
    try {
      final resp = await _api.raw.post<Map<String, dynamic>>(
        '/api/v1/auth/google/exchange',
        data: {'code': code.trim(), 'device_label': kIsWeb ? 'web' : 'mobile'},
      );
      return await _consumeAuthResponse(resp.data);
    } on DioException catch (e) {
      final msg = _extractError(e, 'Không xác thực được mã đăng nhập Google');
      state = AuthState(
        status: AuthStatus.unauthenticated,
        error: msg,
        googleEnabled: state.googleEnabled,
      );
      return false;
    }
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

  Future<void> deleteAccount(String confirmation) async {
    final isGoogleOnly = state.user?.authProvider == 'google';
    final payload = isGoogleOnly
        ? {'email': confirmation.trim(), 'confirm': 'DELETE'}
        : {'password': confirmation, 'confirm': 'DELETE'};
    final response = await _api.raw.post<Map<String, dynamic>>(
      '/api/v1/account/delete',
      data: payload,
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
