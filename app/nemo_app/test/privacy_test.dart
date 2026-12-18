import 'package:dio/dio.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:flutter_secure_storage/flutter_secure_storage.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/providers/app_providers.dart';
import 'package:nemo_app/features/auth/privacy.dart';

void main() {
  testWidgets(
      'Nemo delete dialog cancels, rejects bad password and clears session only on success',
      (tester) async {
    FlutterSecureStorage.setMockInitialValues({});
    final scope = ProviderContainer();
    addTearDown(scope.dispose);
    var calls = 0;
    final api = scope.read(apiClientProvider);
    api.raw.interceptors.add(InterceptorsWrapper(onRequest: (r, h) {
      expect(r.path, '/api/v1/account/delete');
      expect(r.data['confirm'], 'DELETE');
      calls++;
      h.resolve(Response(
          requestOptions: r,
          statusCode: 200,
          data: <String, dynamic>{'ok': r.data['password'] == 'correct'}));
    }));
    await tester.pumpWidget(UncontrolledProviderScope(
        container: scope,
        child: MaterialApp(
            home: Scaffold(
                body: Builder(
                    builder: (context) => TextButton(
                        onPressed: () => showDialog<void>(
                            context: context,
                            builder: (_) => const DeleteNemo()),
                        child: const Text('Open')))))));
    Future<void> press(String label) async {
      await tester.tap(find.text(label));
      await tester.pumpAndSettle();
    }

    await press('Open');
    await press('Hủy');
    expect(calls, 0);
    await press('Open');
    final storage = scope.read(tokenStorageProvider);
    await storage.saveSession(
        accessToken: 'test-session', refreshToken: 'test-refresh');
    await tester.enterText(find.byType(TextField), 'wrong');
    await press('Xóa vĩnh viễn');
    expect(await storage.readAccessToken(), 'test-session');
    await tester.enterText(find.byType(TextField), 'correct');
    await press('Xóa vĩnh viễn');
    expect(await storage.readAccessToken(), isNull);
    expect(await storage.readRefreshToken(), isNull);
    expect(calls, 2);
    expect(find.byType(DeleteNemo), findsNothing);
  });
}
