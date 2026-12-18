import 'dart:async';
import 'dart:convert';
import 'dart:typed_data';

import 'package:dio/dio.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:flutter_secure_storage/flutter_secure_storage.dart';
import 'package:nemo_app/core/storage/token_storage.dart';
import 'package:nemo_app/features/auth/auth_controller.dart';
import 'package:nemo_app/core/network/api_client.dart';

class TestAdapter implements HttpClientAdapter {
  TestAdapter(this.respond);
  final ResponseBody Function(RequestOptions) respond;
  @override
  void close({bool force = false}) {}
  @override
  Future<ResponseBody> fetch(RequestOptions options,
          Stream<Uint8List>? requestStream, Future<void>? cancelFuture) async =>
      respond(options);
}

String jwt(DateTime expires) =>
    'header.${base64Url.encode(utf8.encode(jsonEncode({
          'exp': expires.millisecondsSinceEpoch ~/ 1000
        })))}.signature';

ResponseBody jsonResponse(int status) =>
    ResponseBody.fromString('{}', status, headers: {
      Headers.contentTypeHeader: [Headers.jsonContentType]
    });

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();
  test('temporary auth restore failure preserves tokens and can retry',
      () async {
    FlutterSecureStorage.setMockInitialValues({});
    final storage = TokenStorage();
    await storage.saveSession(accessToken: 'old', refreshToken: 'refresh');
    bool online = false;
    final api = NemoApiClient(
        readAccessToken: storage.readAccessToken,
        refreshAccessToken: () async => null);
    api.raw.httpClientAdapter = TestAdapter((options) => online
        ? ResponseBody.fromString(
            '{"user":{"id":"user","email":"test@example.org","display_name":"Test"}}',
            200,
            headers: {
                Headers.contentTypeHeader: [Headers.jsonContentType]
              })
        : jsonResponse(503));
    final auth = AuthController(api: api, storage: storage);
    final restored = Completer<void>();
    final remove = auth.addListener((value) {
      if (value.error != null && !restored.isCompleted) restored.complete();
    });
    await restored.future.timeout(const Duration(seconds: 5));
    remove();
    expect(auth.state.status, AuthStatus.unknown);
    expect(await storage.readRefreshToken(), 'refresh');
    online = true;
    await auth.restoreSession();
    expect(auth.state.status, AuthStatus.authenticated);
    auth.dispose();
  });
  test('expired session refreshes once before simultaneous requests', () async {
    var token = jwt(DateTime.now().subtract(const Duration(minutes: 1)));
    var refreshes = 0;
    final client = NemoApiClient(
        readAccessToken: () async => token,
        refreshAccessToken: () async {
          refreshes++;
          await Future<void>.delayed(const Duration(milliseconds: 20));
          return token = jwt(DateTime.now().add(const Duration(minutes: 15)));
        });
    client.raw.httpClientAdapter = TestAdapter((options) {
      expect(options.headers['Authorization'], 'Bearer $token');
      return jsonResponse(200);
    });
    await Future.wait(
        [client.raw.get('/api/v1/auth/me'), client.raw.get('/api/v1/devices')]);
    expect(refreshes, 1);
  });

  test('auth/me 401 retries using renewed token and retry errors complete',
      () async {
    var token = 'old';
    var refreshes = 0;
    final client = NemoApiClient(
        readAccessToken: () async => token,
        refreshAccessToken: () async {
          refreshes++;
          return token = 'new';
        });
    client.raw.httpClientAdapter = TestAdapter((options) =>
        options.headers['Authorization'] == 'Bearer old'
            ? jsonResponse(401)
            : jsonResponse(503));
    await expectLater(
        client.raw.get('/api/v1/auth/me'), throwsA(isA<DioException>()));
    expect(refreshes, 1);
  });
}
