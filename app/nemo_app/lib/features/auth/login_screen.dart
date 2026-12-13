import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:go_router/go_router.dart';

import '../../core/media/deskbot_media.dart';
import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';

class LoginScreen extends ConsumerStatefulWidget {
  const LoginScreen({super.key});

  @override
  ConsumerState<LoginScreen> createState() => _LoginScreenState();
}

class _LoginScreenState extends ConsumerState<LoginScreen> {
  final _formKey = GlobalKey<FormState>();
  final _emailCtrl = TextEditingController();
  final _passwordCtrl = TextEditingController();
  bool _obscure = true;

  @override
  void dispose() {
    _emailCtrl.dispose();
    _passwordCtrl.dispose();
    super.dispose();
  }

  Future<void> _submit() async {
    if (!(_formKey.currentState?.validate() ?? false)) return;
    final ok = await ref.read(authControllerProvider.notifier).login(
          email: _emailCtrl.text,
          password: _passwordCtrl.text,
        );
    if (ok && mounted) {
      context.go('/');
    }
  }

  @override
  Widget build(BuildContext context) {
    final auth = ref.watch(authControllerProvider);
    return Scaffold(
      backgroundColor: NemoTheme.surfaceSoft,
      body: SafeArea(
        child: Center(
          child: SingleChildScrollView(
            padding: const EdgeInsets.all(18),
            child: ConstrainedBox(
              constraints: const BoxConstraints(maxWidth: 400),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.stretch,
                children: [
                  DeskbotHeroBackdropCard(
                    imagePath: DeskbotMedia.heroPhoto,
                    padding: const EdgeInsets.all(22),
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.start,
                      children: [
                        Text(
                          'CHOTDIY / ROBOTICS',
                          style: NemoTheme.eyebrowStyle(dark: true, color: NemoTheme.accentHover),
                        ),
                        const SizedBox(height: 12),
                        const StudioWordmark(darkBackground: true, subtitle: 'NEMO APP'),
                        const SizedBox(height: 12),
                        const Text(
                          'Đăng nhập để đồng bộ lịch trình, bộ nhớ MCP và điều khiển Deskbot-2 từ điện thoại.',
                          style: TextStyle(color: Color(0xFFE4E4E7), fontSize: 13, height: 1.45),
                        ),
                      ],
                    ),
                  ),
                  const SizedBox(height: 14),
                  Card(
                    child: Padding(
                      padding: const EdgeInsets.all(20),
                      child: Form(
                        key: _formKey,
                        child: Column(
                          crossAxisAlignment: CrossAxisAlignment.stretch,
                          children: [
                            Text(
                              '01 / ĐĂNG NHẬP TÀI KHOẢN',
                              style: NemoTheme.eyebrowStyle(),
                            ),
                            const SizedBox(height: 14),
                            TextFormField(
                              controller: _emailCtrl,
                              keyboardType: TextInputType.emailAddress,
                              decoration: const InputDecoration(
                                labelText: 'Email',
                                prefixIcon: Icon(CupertinoIcons.mail, size: 19),
                              ),
                              validator: (v) {
                                if (v == null || !v.contains('@')) return 'Email không hợp lệ';
                                return null;
                              },
                            ),
                            const SizedBox(height: 14),
                            TextFormField(
                              controller: _passwordCtrl,
                              obscureText: _obscure,
                              decoration: InputDecoration(
                                labelText: 'Mật khẩu',
                                prefixIcon: const Icon(CupertinoIcons.lock, size: 19),
                                suffixIcon: IconButton(
                                  onPressed: () => setState(() => _obscure = !_obscure),
                                  icon: Icon(
                                    _obscure ? CupertinoIcons.eye_slash : CupertinoIcons.eye,
                                    size: 19,
                                  ),
                                ),
                              ),
                              validator: (v) {
                                if (v == null || v.length < 8) return 'Tối thiểu 8 ký tự';
                                return null;
                              },
                            ),
                            if (auth.error != null) ...[
                              const SizedBox(height: 12),
                              Container(
                                padding: const EdgeInsets.all(10),
                                decoration: BoxDecoration(
                                  color: NemoTheme.dangerSoft,
                                  borderRadius: BorderRadius.circular(10),
                                  border: Border.all(color: const Color(0xFFE2ACB0)),
                                ),
                                child: Text(
                                  auth.error!,
                                  style: const TextStyle(color: NemoTheme.danger, fontSize: 12.5),
                                ),
                              ),
                            ],
                            const SizedBox(height: 18),
                            FilledButton(
                              onPressed: auth.busy ? null : _submit,
                              child: auth.busy
                                  ? const SizedBox(
                                      height: 18,
                                      width: 18,
                                      child: CircularProgressIndicator(strokeWidth: 2),
                                    )
                                  : const Text('Đăng nhập Studio'),
                            ),
                            const SizedBox(height: 10),
                            OutlinedButton(
                              onPressed: auth.busy ? null : () => context.go('/register'),
                              child: const Text('Chưa có tài khoản? Đăng ký mới'),
                            ),
                          ],
                        ),
                      ),
                    ),
                  ),
                ],
              ),
            ),
          ),
        ),
      ),
    );
  }
}
