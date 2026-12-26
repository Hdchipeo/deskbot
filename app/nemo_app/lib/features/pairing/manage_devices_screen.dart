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
  String? _busy;

  Future<void> _unlink(NemoDevice device) async {
    final controller = ref.read(deviceControllerProvider.notifier);
    bool allowTransfer = true;
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (context) => StatefulBuilder(
        builder: (context, setDialogState) => AlertDialog(
          title: const Text('Hủy liên kết Deskbot?'),
          content: Column(
            mainAxisSize: MainAxisSize.min,
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              Text(
                  'Thiết bị ${device.name} (${device.deviceId}) sẽ được gỡ khỏi tài khoản này. Bạn có thể ghép nối lại sau bằng mã trên thiết bị.'),
              const SizedBox(height: 12),
              CheckboxListTile(
                contentPadding: EdgeInsets.zero,
                controlAffinity: ListTileControlAffinity.leading,
                value: allowTransfer,
                onChanged: (v) =>
                    setDialogState(() => allowTransfer = v ?? true),
                title: const Text(
                  'Cho phép tài khoản khác ghép nối lại (chuyển nhượng)',
                  style: TextStyle(fontSize: 13),
                ),
              ),
            ],
          ),
          actions: [
            TextButton(
                onPressed: () => Navigator.pop(context, false),
                child: const Text('Giữ liên kết')),
            TextButton(
                onPressed: () => Navigator.pop(context, true),
                child: const Text('Hủy liên kết')),
          ],
        ),
      ),
    );
    if (confirmed != true ||
        !mounted ||
        controller != ref.read(deviceControllerProvider.notifier)) {
      return;
    }
    setState(() => _busy = device.deviceId);
    bool ok;
    try {
      ok = await controller.unlinkDevice(
        device.deviceId,
        allowTransfer: allowTransfer,
      );
    } finally {
      if (mounted) setState(() => _busy = null);
    }
    if (!mounted || controller != ref.read(deviceControllerProvider.notifier)) {
      return;
    }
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
              trailing: _busy == device.deviceId
                  ? const SizedBox(
                      width: 24,
                      height: 24,
                      child: CircularProgressIndicator(strokeWidth: 2))
                  : TextButton(
                      onPressed: _busy == null ? () => _unlink(device) : null,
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
