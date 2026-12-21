import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/models/nemo_models.dart';
import '../../core/providers/app_providers.dart';

class ManageDevicesScreen extends ConsumerStatefulWidget {
  const ManageDevicesScreen({super.key});

  @override
  ConsumerState<ManageDevicesScreen> createState() =>
      _ManageDevicesScreenState();
}

class _ManageDevicesScreenState extends ConsumerState<ManageDevicesScreen> {
  final Set<String> _busy = {};

  Future<void> _unlink(NemoDevice device) async {
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (context) => AlertDialog(
        title: const Text('Hủy liên kết Deskbot?'),
        content: Text(
            'Thiết bị ${device.name} (${device.deviceId}) sẽ được gỡ khỏi tài khoản này. Bạn có thể ghép nối lại sau bằng mã trên thiết bị.'),
        actions: [
          TextButton(
              onPressed: () => Navigator.pop(context, false),
              child: const Text('Giữ liên kết')),
          TextButton(
              onPressed: () => Navigator.pop(context, true),
              child: const Text('Hủy liên kết')),
        ],
      ),
    );
    if (confirmed != true || !mounted) return;
    setState(() => _busy.add(device.deviceId));
    final ok = await ref
        .read(deviceControllerProvider.notifier)
        .unlinkDevice(device.deviceId);
    if (!mounted) return;
    setState(() => _busy.remove(device.deviceId));
    ScaffoldMessenger.of(context).showSnackBar(SnackBar(
        content: Text(ok
            ? 'Đã hủy liên kết ${device.name}'
            : ref.read(deviceControllerProvider).error ??
                'Không thể hủy liên kết thiết bị')));
  }

  @override
  Widget build(BuildContext context) {
    final devices = ref.watch(deviceControllerProvider);
    return Scaffold(
      appBar: AppBar(title: const Text('Quản lý thiết bị')),
      body: ListView(
        padding: const EdgeInsets.all(16),
        children: [
          if (devices.devices.isEmpty)
            const Center(child: Text('Chưa có thiết bị liên kết')),
          for (final device in devices.devices)
            Card(
                child: ListTile(
              leading: Icon(device.deviceId == devices.activeDeviceId
                  ? CupertinoIcons.checkmark_circle_fill
                  : Icons.devices),
              title: Text(device.name),
              subtitle: Text(device.deviceId),
              trailing: _busy.contains(device.deviceId)
                  ? const SizedBox(
                      width: 24,
                      height: 24,
                      child: CircularProgressIndicator(strokeWidth: 2))
                  : TextButton(
                      onPressed: () => _unlink(device),
                      style: TextButton.styleFrom(
                          foregroundColor: Theme.of(context).colorScheme.error),
                      child: const Text('Hủy liên kết'),
                    ),
            )),
        ],
      ),
    );
  }
}
