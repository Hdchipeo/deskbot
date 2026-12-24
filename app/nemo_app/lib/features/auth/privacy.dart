import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:url_launcher/url_launcher.dart';
import '../../core/providers/app_providers.dart';

Future<void> openPrivacy(BuildContext context) async {
  try {
    if (await launchUrl(Uri.parse('https://deskbot-api.chotdiy.store/privacy'),
        mode: LaunchMode.externalApplication)) return;
  } catch (_) {}
  if (context.mounted) {
    ScaffoldMessenger.of(context).showSnackBar(const SnackBar(
        content: SelectableText('https://deskbot-api.chotdiy.store/privacy')));
  }
}

class DeleteNemo extends ConsumerStatefulWidget {
  const DeleteNemo({super.key});
  @override
  ConsumerState<DeleteNemo> createState() => _DeleteNemoState();
}

class _DeleteNemoState extends ConsumerState<DeleteNemo> {
  final password = TextEditingController();
  bool busy = false;
  String? error;
  @override
  void dispose() {
    password.dispose();
    super.dispose();
  }

  Future<void> remove() async {
    if (busy || password.text.isEmpty) return;
    setState(() => busy = true);
    try {
      await ref
          .read(authControllerProvider.notifier)
          .deleteAccount(password.text);
      if (mounted) Navigator.of(context).pop();
    } catch (_) {
      if (mounted)
        setState(() {
          busy = false;
          error =
              'Chưa xác nhận được. Kiểm tra mật khẩu, kết nối hoặc liên hệ Nemo Lab.';
        });
    }
  }

  @override
  Widget build(BuildContext context) {
    final user = ref.watch(authControllerProvider).user;
    final isGoogleOnly = user?.authProvider == 'google';
    return PopScope(
        canPop: !busy,
        child: AlertDialog(
            scrollable: true,
            title: const Text('Xóa tài khoản Nemo?'),
            content: Column(mainAxisSize: MainAxisSize.min, children: [
              Text(user?.email ?? ''),
              const Text(
                  'Xóa vĩnh viễn hồ sơ, phiên đăng nhập, lịch và ký ức trên Nemo Cloud. Mọi robot sẽ bị gỡ liên kết. Cần đặt lại thiết bị trước khi ghép lại. Dữ liệu trên bo và thẻ SD vẫn còn.'),
              TextField(
                  controller: password,
                  enabled: !busy,
                  obscureText: !isGoogleOnly,
                  autocorrect: false,
                  enableSuggestions: false,
                  keyboardType: isGoogleOnly
                      ? TextInputType.emailAddress
                      : TextInputType.visiblePassword,
                  decoration: InputDecoration(
                      labelText: isGoogleOnly
                          ? 'Nhập lại email để xác nhận'
                          : 'Nhập lại mật khẩu')),
              if (error != null) Text(error!)
            ]),
            actions: [
              TextButton(
                  onPressed: busy ? null : () => Navigator.pop(context),
                  child: const Text('Hủy')),
              TextButton(
                  onPressed: busy ? null : remove,
                  child: Text(busy ? 'Đang xóa…' : 'Xóa vĩnh viễn',
                      style: const TextStyle(color: Colors.red)))
            ]));
  }
}
