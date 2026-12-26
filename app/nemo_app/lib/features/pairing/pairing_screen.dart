import 'package:flutter/cupertino.dart';
import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:go_router/go_router.dart';
import 'package:mobile_scanner/mobile_scanner.dart';

import '../../core/media/deskbot_media.dart';
import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';

class PairingScreen extends ConsumerStatefulWidget {
  const PairingScreen({super.key});

  @override
  ConsumerState<PairingScreen> createState() => _PairingScreenState();
}

class _PairingScreenState extends ConsumerState<PairingScreen> {
  final _codeCtrl = TextEditingController();
  final _nameCtrl = TextEditingController(text: 'Nemo');
  bool _scanning = false;

  @override
  void dispose() {
    _codeCtrl.dispose();
    _nameCtrl.dispose();
    super.dispose();
  }

  String _extractClaimCode(String raw) {
    final trimmed = raw.trim();
    final uri = Uri.tryParse(trimmed);
    if (uri != null && uri.queryParameters['code'] != null) {
      return uri.queryParameters['code']!.trim().toUpperCase();
    }
    final match = RegExp(r'[A-Z0-9]{6}').firstMatch(trimmed.toUpperCase());
    return match?.group(0) ?? trimmed.toUpperCase();
  }

  Future<void> _claim() async {
    final code = _codeCtrl.text.trim().toUpperCase();
    if (code.length != 6) return;
    final ok = await ref
        .read(deviceControllerProvider.notifier)
        .claimDevice(code: code, name: _nameCtrl.text);
    if (ok && mounted) {
      context.go('/');
    }
  }

  @override
  Widget build(BuildContext context) {
    final devState = ref.watch(deviceControllerProvider);
    return Scaffold(
      backgroundColor: NemoTheme.surfaceSoft,
      appBar: AppBar(title: const Text('Kết nối Deskbot-2')),
      body: ListView(
        padding: const EdgeInsets.all(16),
        children: [
          DeskbotHeroBackdropCard(
            imagePath: DeskbotMedia.closeupPhoto,
            padding: const EdgeInsets.all(18),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text(
                  'DESKBOT NEMO',
                  style: NemoTheme.eyebrowStyle(dark: true, color: NemoTheme.accentHover),
                ),
                const SizedBox(height: 8),
                const Text(
                  'Nhìn màn hình tròn Deskbot',
                  style: TextStyle(
                    color: Colors.white,
                    fontSize: 18,
                    fontWeight: FontWeight.w800,
                  ),
                ),
                const SizedBox(height: 6),
                const Text(
                  'Mã ghép nối 6 ký tự và QR sẽ hiện trực tiếp trên mặt Deskbot sau khi kết nối Wi-Fi.',
                  style: TextStyle(color: Color(0xFFE4E4E7), fontSize: 12.5, height: 1.4),
                ),
              ],
            ),
          ),
          const SizedBox(height: 12),
          Card(
            child: Padding(
              padding: const EdgeInsets.all(18),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  Text('BƯỚC 1 · KẾT NỐI WI-FI DESKBOT', style: NemoTheme.eyebrowStyle()),
                  const SizedBox(height: 8),
                  const Text(
                    'Nếu Deskbot chưa có mạng, chạm màn hình robot để chọn Wi-Fi hoặc kết nối tới điểm phát Wi-Fi "Xiaozhi-Nemo" rồi chọn mạng gia đình.',
                    style: TextStyle(color: NemoTheme.inkMuted, fontSize: 13, height: 1.45),
                  ),
                ],
              ),
            ),
          ),
          const SizedBox(height: 12),
          Card(
            child: Padding(
              padding: const EdgeInsets.all(18),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  Text('BƯỚC 2 · GHÉP NỐI BẰNG MÃ 6 KÝ TỰ', style: NemoTheme.eyebrowStyle()),
                  const SizedBox(height: 10),
                  if (_scanning)
                    Container(
                      height: 210,
                      decoration: BoxDecoration(
                        borderRadius: BorderRadius.circular(16),
                        border: Border.all(color: NemoTheme.accent, width: 2),
                      ),
                      child: ClipRRect(
                        borderRadius: BorderRadius.circular(14),
                        child: MobileScanner(
                          onDetect: (capture) {
                            final raw = capture.barcodes.firstOrNull?.rawValue;
                            if (raw != null && raw.isNotEmpty) {
                              setState(() {
                                _codeCtrl.text = _extractClaimCode(raw);
                                _scanning = false;
                              });
                            }
                          },
                        ),
                      ),
                    )
                  else
                    OutlinedButton.icon(
                      onPressed: kIsWeb ? null : () => setState(() => _scanning = true),
                      icon: const Icon(CupertinoIcons.qrcode_viewfinder, size: 19),
                      label: const Text(
                        kIsWeb ? 'Quét QR khả dụng trên Android / iOS' : 'Mở camera quét mã QR',
                      ),
                    ),
                  const SizedBox(height: 14),
                  TextField(
                    controller: _codeCtrl,
                    maxLength: 6,
                    style: NemoTheme.monoStyle(size: 18, weight: FontWeight.w700),
                    textCapitalization: TextCapitalization.characters,
                    decoration: const InputDecoration(
                      labelText: 'Mã ghép nối (6 ký tự)',
                      hintText: 'VD: A7K9M2',
                    ),
                  ),
                  const SizedBox(height: 10),
                  TextField(
                    controller: _nameCtrl,
                    decoration: const InputDecoration(
                      labelText: 'Đặt tên Deskbot',
                    ),
                  ),
                  if (devState.error != null) ...[
                    const SizedBox(height: 10),
                    Text(
                      devState.error!,
                      style: const TextStyle(color: NemoTheme.danger, fontSize: 13),
                    ),
                  ],
                  const SizedBox(height: 16),
                  SizedBox(
                    width: double.infinity,
                    child: FilledButton(
                      onPressed: devState.loading ? null : _claim,
                      child: devState.loading
                          ? const SizedBox(
                              height: 18,
                              width: 18,
                              child: CircularProgressIndicator(strokeWidth: 2),
                            )
                          : const Text('Ghép nối thiết bị'),
                    ),
                  ),
                ],
              ),
            ),
          ),
        ],
      ),
    );
  }
}
