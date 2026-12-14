import 'dart:async';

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
    String baseUrl = AppConfig.apiBaseUrl,
  })  : _readAccessToken = readAccessToken,
        _refreshAccessToken = refreshAccessToken,
        _dio = Dio(
          BaseOptions(
            baseUrl: baseUrl,
            connectTimeout: AppConfig.connectTimeout,
            receiveTimeout: AppConfig.receiveTimeout,
            headers: {'Content-Type': 'application/json'},
          ),
        ) {
    _dio.interceptors.add(
      InterceptorsWrapper(
        onRequest: (options, handler) async {
          final token = await _readAccessToken();
          if (token != null && token.isNotEmpty) {
            options.headers['Authorization'] = 'Bearer $token';
          }
          handler.next(options);
        },
        onError: (error, handler) async {
          final status = error.response?.statusCode;
          final alreadyRetried = error.requestOptions.extra['_retried'] == true;
          final isAuthEndpoint = error.requestOptions.path.startsWith('/api/v1/auth/');
          if (status == 401 && !alreadyRetried && !isAuthEndpoint) {
            final newToken = await _singleFlightRefresh();
            if (newToken != null && newToken.isNotEmpty) {
              error.requestOptions.extra['_retried'] = true;
              error.requestOptions.headers['Authorization'] = 'Bearer $newToken';
              final retryResp = await _dio.fetch<dynamic>(error.requestOptions);
              handler.resolve(retryResp);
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

  Future<String?> _singleFlightRefresh() {
    _refreshInFlight ??= _refreshAccessToken().whenComplete(() {
      _refreshInFlight = null;
    });
    return _refreshInFlight!;
  }
}
