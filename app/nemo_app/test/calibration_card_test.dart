import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/features/customize/calibration_card.dart';

void main() {
  for (final cancel in [true, false]) {
    testWidgets(
        cancel ? 'Stop the active test' : 'One tap then poll to completion',
        (tester) async {
      final actions = <String>[];
      await tester.pumpWidget(MaterialApp(
          home: Scaffold(
              body: CalibrationCard(
        connected: true,
        send: (params) async {
          final action = params['action'] as String;
          actions.add(action);
          if (action != 'start') expect(params['session'], 42);
          return {
            'ok': true,
            'data': {
              'running': action == 'start',
              'session': 42,
              'message': action == 'start'
                  ? 'Đang đo'
                  : action == 'cancel'
                      ? 'Đã dừng'
                      : 'Đã lưu IMU',
            }
          };
        },
      ))));
      await tester.tap(find.text('Hiệu chuẩn'));
      await tester.pump();
      expect(find.text('Đang đo'), findsOneWidget);
      if (cancel) await tester.tap(find.text('Dừng'));
      await tester.pump(const Duration(seconds: 1));
      await tester.pump();
      expect(actions, ['start', cancel ? 'cancel' : 'status']);
      expect(find.text(cancel ? 'Đã dừng' : 'Đã lưu IMU'), findsOneWidget);
    });
  }
  testWidgets('Offline button is disabled', (tester) async {
    await tester.pumpWidget(MaterialApp(
        home: Scaffold(
            body: CalibrationCard(
      connected: false,
      send: (_) async => fail('offline RPC'),
    ))));
    await tester.tap(find.text('Hiệu chuẩn'));
    await tester.pump();
    expect(find.text('Kết nối với Nemo để hiệu chuẩn.'), findsOneWidget);
  });
  testWidgets('Reconnect queries the original session without restarting',
      (tester) async {
    final actions = <String>[];
    Widget card(bool connected) => MaterialApp(
            home: Scaffold(
                body: CalibrationCard(
          connected: connected,
          send: (params) async {
            final action = params['action'] as String;
            actions.add(action);
            if (action == 'status') expect(params['session'], 123);
            return {
              'ok': true,
              'data': {
                'running': action == 'start',
                'session': 123,
                'message':
                    action == 'start' ? 'Đang đo' : 'Mất kết nối với app.',
              }
            };
          },
        )));
    await tester.pumpWidget(card(true));
    await tester.tap(find.text('Hiệu chuẩn'));
    await tester.pump();
    await tester.pumpWidget(card(false));
    await tester.pump(const Duration(seconds: 4));
    expect(actions, ['start']);
    await tester.pumpWidget(card(true));
    await tester.pump(Duration.zero);
    await tester.pump();
    expect(actions, ['start', 'status']);
    expect(find.text('Mất kết nối với app.'), findsOneWidget);
  });
}
