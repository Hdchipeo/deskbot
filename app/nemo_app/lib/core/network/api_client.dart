import 'dart:async';
import 'dart:convert';

import 'package:dio/dio.dart';

import '../config/app_config.dart';

typedef TokenReader = Future<String?> Function();
typedef TokenRefresher = Future<String?> Function();

/// HTTP REST client for `deskbot-api.chotdiy.store` with Bearer JWT injection
/// and single-flight 401 refresh support.
class NemoApiClient {
  NemoApiClient({
    required TokenReader readAccessToken,
    required TokenRefresher refreshAccessToken,
    String? baseUrl,
  })  : _readAccessToken = readAccessToken,
        _refreshAccessToken = refreshAccessToken,
        _dio = Dio(
          BaseOptions(
            baseUrl: baseUrl ?? AppConfig.resolvedApiBaseUrl,
            connectTimeout: AppConfig.connectTimeout,
            receiveTimeout: AppConfig.receiveTimeout,
            headers: {'Content-Type': 'application/json'},
          ),
        ) {
    _dio.interceptors.add(
      InterceptorsWrapper(
        onRequest: (options, handler) async {
          final path = options.path;
          final public =
              path.startsWith('/api/v1/auth/') && path != '/api/v1/auth/me';
          String? token;
          try {
            token = public ? null : await freshToken();
          } catch (error) {
            handler.reject(DioException(requestOptions: options, error: error));
            return;
          }
          if (token != null && token.isNotEmpty) {
            options.headers['Authorization'] = 'Bearer $token';
          }
          handler.next(options);
        },
        onError: (error, handler) async {
          final status = error.response?.statusCode;
          final alreadyRetried = error.requestOptions.extra['_retried'] == true;
          final path = error.requestOptions.path;
          final isAuthEndpoint =
              path.startsWith('/api/v1/auth/') && path != '/api/v1/auth/me';
          if (status == 401 && !alreadyRetried && !isAuthEndpoint) {
            String? newToken;
            try {
              final current = await _readAccessToken();
              final sent = error.requestOptions.headers['Authorization'];
              newToken = current != null && sent != 'Bearer $current'
                  ? current
                  : await _singleFlightRefresh();
            } catch (_) {
              handler.next(error);
              return;
            }
            if (newToken != null && newToken.isNotEmpty) {
              error.requestOptions.extra['_retried'] = true;
              error.requestOptions.headers['Authorization'] =
                  'Bearer $newToken';
              try {
                final retryResp =
                    await _dio.fetch<dynamic>(error.requestOptions);
                handler.resolve(retryResp);
              } on DioException catch (retryError) {
                handler.next(retryError);
              }
              return;
            }
          }
          handler.next(error);
        },
      ),
    );
  }

  final Dio _dio;
  final TokenReader _readAccessToken;
  final TokenRefresher _refreshAccessToken;
  Future<String?>? _refreshInFlight;

  Dio get raw => _dio;

  Future<String?> refreshToken() => _singleFlightRefresh();

  static DateTime? tokenExpiry(String? token) {
    try {
      final payload = jsonDecode(utf8.decode(
          base64Url.decode(base64Url.normalize(token!.split('.')[1])))) as Map;
      return DateTime.fromMillisecondsSinceEpoch(
          (payload['exp'] as num).toInt() * 1000,
          isUtc: true);
    } catch (_) {
      return null;
    }
  }

  Future<String?> freshToken() async {
    final token = await _readAccessToken();
    final expiry = tokenExpiry(token);
    if (token == null ||
        (expiry != null &&
            expiry.isBefore(DateTime.now().add(const Duration(seconds: 60))))) {
      return await _singleFlightRefresh() ?? token;
    }
    return token;
  }

  Future<String?> _singleFlightRefresh() {
    _refreshInFlight ??= _refreshAccessToken().whenComplete(() {
      _refreshInFlight = null;
    });
    return _refreshInFlight!;
  }
}
