import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/models/nemo_models.dart';
import 'package:nemo_app/features/customize/voice_assistant_card.dart';

void main() {
  testWidgets(
      'loads config and renders daily usage gauge without API key or billing UI',
      (tester) async {
    await tester.pumpWidget(
      MaterialApp(
        home: Scaffold(
          body: SingleChildScrollView(
            child: VoiceAssistantCard(
              deviceId: 'deskbot-01',
              online: true,
              loadConfig: (id) async {
                expect(id, 'deskbot-01');
                return const VoiceAssistantConfig(
                  deviceId: 'deskbot-01',
                  mode: 'nemo_pilot',
                  preset: 'vi_general',
                  language: 'vi-VN',
                  voice: 'Puck',
                  idleSeconds: 20,
                  dailyMinutesLimit: 30,
                  gatewayEnabled: true,
                  usageToday: VoiceUsageToday(
                    sessions: 4,
                    usedSec: 720,
                    limitSec: 1800,
                    remainingSec: 1080,
                  ),
                );
              },
            ),
          ),
        ),
      ),
    );
    await tester.pumpAndSettle();

    expect(find.text('Trợ lý giọng nói Nemo'), findsOneWidget);
    expect(find.text('Hôm nay: 12 / 30 phút (Giai đoạn thử nghiệm)'),
        findsOneWidget);
    expect(find.textContaining('API key'), findsNothing);
    expect(find.textContaining('Nạp tiền'), findsNothing);
    expect(find.textContaining('Thanh toán'), findsNothing);
  });

  testWidgets('switches to English practice, selects Aoede, and saves payload',
      (tester) async {
    Map<String, dynamic>? savedPayload;
    await tester.pumpWidget(
      MaterialApp(
        home: Scaffold(
          body: SingleChildScrollView(
            child: VoiceAssistantCard(
              deviceId: 'deskbot-01',
              online: true,
              loadConfig: (_) async => const VoiceAssistantConfig(
                deviceId: 'deskbot-01',
                mode: 'nemo_pilot',
                preset: 'vi_general',
                language: 'vi-VN',
                voice: '',
                idleSeconds: 20,
              ),
              saveConfig: (id, payload) async {
                expect(id, 'deskbot-01');
                savedPayload = payload;
                return (
                  config: const VoiceAssistantConfig(
                    deviceId: 'deskbot-01',
                    mode: 'nemo_pilot',
                    preset: 'english_practice',
                    language: 'en-US',
                    voice: 'Aoede',
                    idleSeconds: 20,
                  ),
                  pushed: true,
                );
              },
            ),
          ),
        ),
      ),
    );
    await tester.pumpAndSettle();

    await tester.tap(find.text('Luyện tiếng Anh'));
    await tester.pump();
    await tester.tap(find.text('Aoede'));
    await tester.pump();
    await tester.tap(find.text('Lưu & đồng bộ xuống Nemo'));
    await tester.pumpAndSettle();

    expect(savedPayload, {
      'mode': 'nemo_pilot',
      'preset': 'english_practice',
      'language': 'en-US',
      'voice': 'Aoede',
      'idle_seconds': 20,
    });
    expect(find.text('Đã lưu và đồng bộ ngay xuống Nemo'), findsOneWidget);
  });

  testWidgets('ignores stale response after switching active device',
      (tester) async {
    final oldDevice = Completer<VoiceAssistantConfig>();

    Widget buildCard(String id) => MaterialApp(
          home: Scaffold(
            body: SingleChildScrollView(
              child: VoiceAssistantCard(
                deviceId: id,
                online: true,
                loadConfig: (dev) async {
                  if (dev == 'deskbot-01') return oldDevice.future;
                  return const VoiceAssistantConfig(
                    deviceId: 'deskbot-02',
                    mode: 'xiaozhi',
                    usageToday: VoiceUsageToday(
                      usedSec: 120,
                      limitSec: 1800,
                    ),
                  );
                },
              ),
            ),
          ),
        );

    await tester.pumpWidget(buildCard('deskbot-01'));
    await tester.pump();
    await tester.pumpWidget(buildCard('deskbot-02'));
    await tester.pumpAndSettle();

    // Now resolve the stale deskbot-01 request.
    oldDevice.complete(
      const VoiceAssistantConfig(
        deviceId: 'deskbot-01',
        mode: 'nemo_pilot',
        usageToday: VoiceUsageToday(usedSec: 1500, limitSec: 1800),
      ),
    );
    await tester.pumpAndSettle();

    expect(find.text('Hôm nay: 2 / 30 phút (Giai đoạn thử nghiệm)'),
        findsOneWidget);
    expect(find.text('Hôm nay: 25 / 30 phút (Giai đoạn thử nghiệm)'),
        findsNothing);
  });

  testWidgets('shows maintenance banner when gatewayEnabled is false',
      (tester) async {
    await tester.pumpWidget(
      MaterialApp(
        home: Scaffold(
          body: SingleChildScrollView(
            child: VoiceAssistantCard(
              deviceId: 'deskbot-01',
              online: true,
              loadConfig: (_) async => const VoiceAssistantConfig(
                deviceId: 'deskbot-01',
                mode: 'nemo_pilot',
                gatewayEnabled: false,
              ),
            ),
          ),
        ),
      ),
    );
    await tester.pumpAndSettle();

    expect(
      find.text('Nemo Voice đang tạm bảo trì — robot tự dùng DeepSeek.'),
      findsOneWidget,
    );
    expect(find.text('DeepSeek'), findsOneWidget);
    expect(find.text('XiaoZhi'), findsNothing);
    expect(find.text('Tạm dừng'), findsOneWidget);
  });
}
