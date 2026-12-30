import 'dart:async';

import 'package:dio/dio.dart';
import 'package:flutter/material.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/core/models/nemo_models.dart';
import 'package:nemo_app/core/network/ws_client.dart';
import 'package:nemo_app/core/theme/nemo_theme.dart';
import 'package:nemo_app/features/customize/voice_assistant_card.dart';
import 'package:nemo_app/features/customize/voice_preview_player.dart';

class _TestWs extends NemoWsClient {
  _TestWs() : super(readAccessToken: () async => null);
  final stream = StreamController<Map<String, dynamic>>.broadcast(sync: true);
  final conn = StreamController<WsConnectionState>.broadcast(sync: true);
  @override
  Stream<Map<String, dynamic>> get events => stream.stream;
  @override
  Stream<WsConnectionState> get connectionStates => conn.stream;
}

void main() {
  testWidgets(
      'loads config without daily trial quota label, progress bar, API key or billing UI',
      (tester) async {
    await tester.pumpWidget(
      MaterialApp(
        theme: NemoTheme.studio(),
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
                  syncStatus: VoiceSyncStatus(
                    status: 'applied',
                    appliedVersion: 1,
                    routeSynced: true,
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
    expect(find.text('Đã đồng bộ với Nemo'), findsOneWidget);
    expect(find.textContaining('Hôm nay:'), findsNothing);
    expect(find.textContaining('Giai đoạn thử nghiệm'), findsNothing);
    expect(find.byType(LinearProgressIndicator), findsNothing);
    expect(find.textContaining('API key'), findsNothing);
    expect(find.textContaining('Nạp tiền'), findsNothing);
    expect(find.textContaining('Thanh toán'), findsNothing);
  });

  testWidgets('switches to English practice, selects voice, toggles greeting, and saves payload',
      (tester) async {
    Map<String, dynamic>? savedPayload;
    await tester.pumpWidget(
      MaterialApp(
        theme: NemoTheme.studio(),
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
                wakeGreetingEnabled: false,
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
                    wakeGreetingEnabled: true,
                    configVersion: 7,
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
    await tester.ensureVisible(find.text('Lời chào khi đánh thức'));
    await tester.tap(find.text('Lời chào khi đánh thức'));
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
      'wake_greeting_enabled': true,
    });
    expect(find.text('Đã lưu và gửi cài đặt kết nối tới Nemo'), findsOneWidget);
    expect(find.text('Đã đồng bộ với Nemo'), findsOneWidget);
  });

  testWidgets('ignores stale response after switching active device',
      (tester) async {
    final oldDevice = Completer<VoiceAssistantConfig>();

    Widget buildCard(String id) => MaterialApp(
          theme: NemoTheme.studio(),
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
                      remainingSec: 1680,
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

    oldDevice.complete(
      const VoiceAssistantConfig(
        deviceId: 'deskbot-01',
        mode: 'nemo_pilot',
        usageToday: VoiceUsageToday(
          usedSec: 1800,
          limitSec: 1800,
          remainingSec: 0,
        ),
      ),
    );
    await tester.pumpAndSettle();

    expect(find.textContaining('Đang dùng DeepSeek'), findsOneWidget);
    expect(find.textContaining('Đã hết hạn mức'), findsNothing);
  });

  testWidgets('shows maintenance banner when gatewayEnabled is false',
      (tester) async {
    await tester.pumpWidget(
      MaterialApp(
        theme: NemoTheme.studio(),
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

  testWidgets('shows actionable quota exhaustion banner and HTTP 429 error cleanly',
      (tester) async {
    await tester.pumpWidget(
      MaterialApp(
        theme: NemoTheme.studio(),
        home: Scaffold(
          body: SingleChildScrollView(
            child: VoiceAssistantCard(
              deviceId: 'deskbot-04',
              online: true,
              loadConfig: (_) async => const VoiceAssistantConfig(
                deviceId: 'deskbot-04',
                mode: 'nemo_pilot',
                usageToday: VoiceUsageToday(
                  usedSec: 1800,
                  limitSec: 1800,
                  remainingSec: 0,
                ),
              ),
              saveConfig: (_, __) async => throw DioException.badResponse(
                statusCode: 429,
                requestOptions: RequestOptions(path: '/voice-config'),
                response: Response(
                  requestOptions: RequestOptions(path: '/voice-config'),
                  statusCode: 429,
                ),
              ),
            ),
          ),
        ),
      ),
    );
    await tester.pumpAndSettle();

    expect(
      find.text(
        'Đã hết hạn mức giọng nói hôm nay — Nemo tự chuyển sang DeepSeek và sẽ đặt lại vào ngày mai.',
      ),
      findsOneWidget,
    );
    expect(find.byType(LinearProgressIndicator), findsNothing);
    final saveBtn = find.text('Lưu cấu hình');
    await tester.ensureVisible(saveBtn);
    await tester.tap(saveBtn);
    await tester.pumpAndSettle();
    expect(
      find.text(
        'Đã đạt giới hạn sử dụng lúc này. Thử lại sau hoặc chuyển sang DeepSeek.',
      ),
      findsOneWidget,
    );
  });

  testWidgets('refreshes on WS voice_config_updated and shows truthful degraded/offline status',
      (tester) async {
    final ws = _TestWs();
    int loads = 0;
    await tester.pumpWidget(
      MaterialApp(
        theme: NemoTheme.studioDark(),
        home: Scaffold(
          body: SingleChildScrollView(
            child: VoiceAssistantCard(
              deviceId: 'deskbot-04',
              online: true,
              ws: ws,
              loadConfig: (_) async {
                loads++;
                return VoiceAssistantConfig(
                  deviceId: 'deskbot-04',
                  mode: 'nemo_pilot',
                  voice: 'Zephyr',
                  configVersion: loads == 1 ? 6 : 7,
                  syncStatus: VoiceSyncStatus(
                    status: loads == 1 ? 'pending' : 'degraded',
                    appliedVersion: loads == 1 ? null : 7,
                  ),
                );
              },
            ),
          ),
        ),
      ),
    );
    await tester.pumpAndSettle();
    expect(find.text('Đã lưu · Áp dụng ở phiên Nemo Voice tiếp theo'), findsOneWidget);

    ws.stream.add({'type': 'voice_config_updated', 'device_id': 'deskbot-04'});
    await tester.pumpAndSettle();
    expect(loads, 2);
    expect(find.text('Đang dùng giọng gốc ổn định'), findsOneWidget);

    await tester.pumpWidget(const SizedBox());
    await ws.stream.close();
    await ws.conn.close();
    await ws.dispose();
  });

  testWidgets('preview button and custom role prompt work cleanly',
      (tester) async {
    String? previewedVoice;
    String? previewedLang;
    Map<String, dynamic>? savedPayload;

    await tester.pumpWidget(
      MaterialApp(
        theme: NemoTheme.studio(),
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
