import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/models/nemo_models.dart';
import 'package:nemo_app/features/customize/voice_assistant_card.dart';
import 'package:nemo_app/features/customize/voice_preview_player.dart';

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

  testWidgets('switches to English practice, selects a catalog trial voice, and saves payload',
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
                voiceCatalog: ['', 'Leda'],
                trialVoices: ['Leda'],
                configVersion: 6,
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
                    voice: 'Leda',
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
    await tester.tap(find.text('Leda'));
    await tester.pump();
    final saveBtn = find.text('Lưu cấu hình');
    await tester.ensureVisible(saveBtn);
    await tester.tap(saveBtn);
    await tester.pumpAndSettle();

    expect(savedPayload, {
      'expected_config_version': 6,
      'preset': 'english_practice',
      'language': 'en-US',
      'voice': 'Leda',
    });
    expect(find.text('Đã lưu và gửi cài đặt kết nối tới Nemo'), findsOneWidget);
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

  testWidgets('preview button and custom role prompt work cleanly',
      (tester) async {
    String? previewedVoice;
    String? previewedLang;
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
                voice: 'Kore',
                language: 'vi-VN',
              ),
              previewVoice: (voice, language) async {
                previewedVoice = voice;
                previewedLang = language;
                return const VoicePreviewResult(ok: true);
              },
              saveConfig: (_, payload) async {
                savedPayload = payload;
                return (
                  config: VoiceAssistantConfig(
                    deviceId: 'deskbot-01',
                    mode: 'nemo_pilot',
                    voice: 'Kore',
                    language: 'vi-VN',
                    customPrompt: payload['custom_prompt'] as String? ?? '',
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

    await tester.tap(find.text('Nghe thử'));
    await tester.pumpAndSettle();
    expect(previewedVoice, 'Kore');
    expect(previewedLang, 'vi-VN');

    await tester.tap(find.text('Hài hước'));
    await tester.pump();
    final saveBtn = find.text('Lưu cấu hình');
    await tester.ensureVisible(saveBtn);
    await tester.tap(saveBtn);
    await tester.pumpAndSettle();

    expect(
      savedPayload?['custom_prompt'],
      'Vui tính, dí dỏm, hay đùa nhẹ nhàng để người dùng thư giãn.',
    );
  });
}
