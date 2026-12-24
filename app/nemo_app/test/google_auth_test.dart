import 'dart:convert';
import 'dart:typed_data';

import 'package:dio/dio.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:flutter_secure_storage/flutter_secure_storage.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/network/api_client.dart';
import 'package:nemo_app/core/storage/token_storage.dart';
import 'package:nemo_app/features/auth/auth_controller.dart';
import 'package:nemo_app/features/auth/google_auth_button.dart';
import 'package:nemo_app/features/auth/login_screen.dart';
import 'package:nemo_app/features/auth/register_screen.dart';

class _FakeAdapter implements HttpClientAdapter {
  _FakeAdapter(this.handler);
  final ResponseBody Function(RequestOptions) handler;
  @override
  void close({bool force = false}) {}
  @override
  Future<ResponseBody> fetch(
    RequestOptions options,
    Stream<Uint8List>? requestStream,
    Future<void>? cancelFuture,
  ) async =>
      handler(options);
}

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();

  test('exchangeGoogleCode stores session and sets google user provider',
      () async {
    FlutterSecureStorage.setMockInitialValues({});
    final storage = TokenStorage();
    final api = NemoApiClient(
      readAccessToken: storage.readAccessToken,
      refreshAccessToken: () async => null,
    );
    api.raw.httpClientAdapter = _FakeAdapter((opts) {
      if (opts.path == '/api/v1/auth/providers') {
        return ResponseBody.fromString(
          jsonEncode({
            'ok': true,
            'email_password': true,
            'google': {'enabled': true},
          }),
          200,
          headers: {
            Headers.contentTypeHeader: [Headers.jsonContentType],
          },
        );
      }
      if (opts.path == '/api/v1/auth/google/exchange') {
        expect(opts.data['code'], 'nemo_oc_test_123');
        return ResponseBody.fromString(
          jsonEncode({
            'ok': true,
            'access_token': 'acc-google',
            'refresh_token': 'ref-google',
            'user': {
              'id': 'u-google-1',
              'email': 'owner@gmail.com',
              'display_name': 'Nemo Owner',
              'auth_provider': 'google',
              'avatar_url': 'https://lh3.googleusercontent.com/pic.png',
            },
          }),
          200,
          headers: {
            Headers.contentTypeHeader: [Headers.jsonContentType],
          },
        );
      }
      return ResponseBody.fromString('{}', 404);
    });

    final auth = AuthController(api: api, storage: storage);
    addTearDown(auth.dispose);

    final ok = await auth.exchangeGoogleCode('nemo_oc_test_123');
    expect(ok, isTrue);
    expect(auth.state.status, AuthStatus.authenticated);
    expect(auth.state.user?.email, 'owner@gmail.com');
    expect(auth.state.user?.authProvider, 'google');
    expect(await storage.readAccessToken(), 'acc-google');
    expect(await storage.readRefreshToken(), 'ref-google');
  });

  testWidgets('LoginScreen and RegisterScreen show Google auth button',
      (tester) async {
    FlutterSecureStorage.setMockInitialValues({});
    final scope = ProviderContainer();
    addTearDown(scope.dispose);

    await tester.pumpWidget(
      UncontrolledProviderScope(
        container: scope,
        child: const MaterialApp(home: LoginScreen()),
      ),
    );
    await tester.pump();
    expect(find.byType(GoogleAuthButton), findsOneWidget);
    expect(find.text('Tiếp tục với Google'), findsOneWidget);

    await tester.pumpWidget(
      UncontrolledProviderScope(
        container: scope,
        child: const MaterialApp(home: RegisterScreen()),
      ),
    );
    await tester.pump();
    expect(find.byType(GoogleAuthButton), findsOneWidget);
    expect(find.text('Đăng ký với Google'), findsOneWidget);
  });
}
