import 'dart:async';

import 'package:flutter/cupertino.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/providers/app_providers.dart';
import '../../core/theme/nemo_theme.dart';

class FirmwareUpdateScreen extends ConsumerStatefulWidget {
  const FirmwareUpdateScreen({super.key, required this.deviceId});
  final String deviceId;

  @override
  ConsumerState<FirmwareUpdateScreen> createState() =>
      _FirmwareUpdateScreenState();
}

class _FirmwareUpdateScreenState extends ConsumerState<FirmwareUpdateScreen> {
  Timer? _timer;
  Map<String, dynamic>? _data;
  bool _loading = false;
  bool _submitting = false;
  String? _error;

  String get _path =>
      '/api/v1/devices/${Uri.encodeComponent(widget.deviceId)}/ota';

  static const Set<String> _activeStates = {
    'approved',
    'preflight',
    'downloading',
    'verifying',
    'rebooting',
    'pending_verify',
  };

  static const Map<String, String> _stateLabels = {
    'available': 'Có bản cập nhật mới',
    'approved': 'Đang chờ thiết bị sẵn sàng',
    'preflight': 'Đang kiểm tra điều kiện an toàn trước khi tải',
    'downloading': 'Đang tải và ghi firmware',
    'verifying': 'Đang xác minh chữ ký & toàn vẹn dữ liệu',
    'rebooting': 'Đang khởi động lại sang khe firmware mới',
    'pending_verify': 'Đang tự kiểm tra sau khởi động (~30 giây)',
    'valid': 'Cập nhật thành công',
    'rolled_back': 'Đã tự động quay lại firmware trước',
    'failed': 'Cập nhật thất bại',
    'cancelled': 'Yêu cầu đã bị hủy',
  };

  static const Map<String, String> _shortLabels = {
    'available': 'Có bản mới',
    'approved': 'Đang chờ',
    'preflight': 'Kiểm tra',
    'downloading': 'Đang tải',
    'verifying': 'Xác minh',
    'rebooting': 'Khởi động lại',
    'pending_verify': 'Tự kiểm tra',
    'valid': 'Thành công',
    'rolled_back': 'Đã rollback',
    'failed': 'Thất bại',
    'cancelled': 'Đã hủy',
  };

  static const Map<String, String> _stateHints = {
    'approved':
        'Thiết bị sẽ tự động bắt đầu khi không thoại, không phát nhạc và nguồn ổn định.',
    'preflight':
        'Kiểm tra chữ ký manifest, dung lượng khe dự phòng và mức RAM nội bộ.',
    'downloading':
        'Không tắt nguồn thiết bị. Đóng ứng dụng không làm gián đoạn quá trình ghi.',
    'verifying':
        'Đang đối chiếu mã băm SHA-256 và đọc lại dữ liệu trên flash trước khi đổi khe.',
    'rebooting':
        'Thiết bị đang tạm ngắt kết nối để khởi động vào firmware mới.',
    'pending_verify':
        'Bo đang tự kiểm tra display, codec, model và NVS. Chỉ báo thành công khi xác nhận valid.',
  };

  @override
  void initState() {
    super.initState();
    unawaited(_refresh());
    _timer = Timer.periodic(
      const Duration(seconds: 5),
      (_) => unawaited(_refresh()),
    );
  }

  @override
  void dispose() {
    _timer?.cancel();
    super.dispose();
  }

  Future<void> _refresh() async {
    if (_loading || _submitting) return;
    _loading = true;
    try {
      final response = await ref.read(apiClientProvider).raw.get(_path);
      if (!mounted) return;
      setState(() {
        _data = Map<String, dynamic>.from(response.data as Map);
        _error = null;
      });
    } catch (_) {
      if (mounted) {
        setState(
          () => _error =
              'Chưa thể kết nối tới máy chủ để cập nhật trạng thái. Ứng dụng sẽ tự động thử lại.',
        );
      }
    } finally {
      _loading = false;
    }
  }

  String _formatSizeMb(dynamic rawSize) {
    final bytes = (rawSize is num) ? rawSize.toDouble() : 0.0;
    if (bytes <= 0) return 'Không rõ dung lượng';
    return '${(bytes / (1024 * 1024)).toStringAsFixed(2)} MB';
  }

  int _buildNumber(Map? data) {
    final build = data?['build_number'];
    if (build is num) return build.toInt();
    final match =
        RegExp(r'-nemo\.(\d+)$').firstMatch(data?['version']?.toString() ?? '');
    return int.tryParse(match?.group(1) ?? '') ?? 0;
  }

  int get _confirmedBuild {
    final confirmed = _buildNumber(_data?['last_confirmed'] as Map?);
    final job = _data?['job'] as Map?;
    final valid = job?['state'] == 'valid' ? _buildNumber(job) : 0;
    return confirmed > valid ? confirmed : valid;
  }

  Map? get _availableRelease {
    final release = _data?['release'] as Map?;
    final job = _data?['job'] as Map?;
    final build = _buildNumber(release);
    if (release?['release_id'] == null ||
        build <= _buildNumber(_data?['current'] as Map?) ||
        build <= _confirmedBuild ||
        (job?['state'] == 'valid' &&
            job?['release_id'] == release?['release_id'])) {
      return null;
    }
    return release;
  }

  Future<void> _approve(Map release) async {
    final device = widget.deviceId;
    final releaseId = release['release_id'];
    final version = release['version']?.toString() ?? 'mới';
    final sizeLabel = _formatSizeMb(release['size']);
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (context) => AlertDialog(
        title: const Text('Xác nhận cập nhật firmware'),
        content: Text(
          'Thiết bị ${widget.deviceId} sẽ cập nhật lên phiên bản $version ($sizeLabel).\n\n'
          '• Vui lòng duy trì nguồn điện và Wi-Fi.\n'
          '• Quá trình chỉ cập nhật ứng dụng, giữ nguyên assets, ghép đôi và dữ liệu người dùng.\n'
          '• Đóng ứng dụng Nemo không làm gián đoạn việc ghi firmware trên thiết bị.',
        ),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(context, false),
            child: const Text('Hủy'),
          ),
          FilledButton(
            onPressed: () => Navigator.pop(context, true),
            child: const Text('Xác nhận'),
          ),
        ],
      ),
    );
    if (confirmed != true || !mounted) return;

    // Polling can replace the offer while the confirmation dialog is open.
    final latest = _availableRelease;
    if (device != widget.deviceId ||
        _error != null ||
        _activeStates.contains(_data?['job']?['state']) ||
        latest?['release_id'] != releaseId ||
        _buildNumber(latest) != _buildNumber(release)) {
      ScaffoldMessenger.of(context).showSnackBar(const SnackBar(
          content: Text(
              'Trạng thái đã thay đổi. Vui lòng kiểm tra lại bản cập nhật.')));
      return;
    }
    setState(() => _submitting = true);
    try {
      final response = await ref
          .read(apiClientProvider)
          .raw
          .post(_path, data: {'release_id': releaseId});
      if (!mounted) return;
      setState(() {
        _data = {...?_data, 'job': response.data['job']};
        _error = null;
      });
    } catch (_) {
      if (mounted) {
        setState(
          () => _error =
              'Không thể gửi yêu cầu cập nhật. Hãy kiểm tra lại trạng thái và quyền sở hữu thiết bị.',
        );
      }
    } finally {
      if (mounted) setState(() => _submitting = false);
    }
    await _refresh();
  }

  (Color bg, Color fg, IconData icon) _statusStyle(String? state) {
    switch (state) {
      case 'valid':
        return (
          NemoTheme.goodSoft,
          NemoTheme.good,
          CupertinoIcons.checkmark_seal_fill,
        );
      case 'rolled_back':
        return (
          NemoTheme.warnBg,
          NemoTheme.warnInk,
          CupertinoIcons.arrow_uturn_left_circle_fill,
        );
      case 'failed':
      case 'cancelled':
        return (
          NemoTheme.dangerSoft,
          NemoTheme.danger,
          CupertinoIcons.exclamationmark_triangle_fill,
        );
      case 'downloading':
      case 'verifying':
      case 'rebooting':
      case 'pending_verify':
      case 'preflight':
      case 'approved':
        return (
          NemoTheme.accentSoft,
          NemoTheme.accentDeep,
          CupertinoIcons.arrow_down_circle_fill,
        );
      default:
        return (
          NemoTheme.surfaceSoft,
          NemoTheme.inkMuted,
          CupertinoIcons.info_circle,
        );
    }
  }

  Widget _buildStatusBadge(String? state) {
    final (bg, fg, _) = _statusStyle(state);
    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 4),
      decoration: BoxDecoration(
        color: bg,
        borderRadius: BorderRadius.circular(999),
      ),
      child: Text(
        _shortLabels[state] ?? 'Đang chờ',
        style: TextStyle(
          fontSize: 11.5,
          fontWeight: FontWeight.w700,
          color: fg,
        ),
      ),
    );
  }

  @override
  Widget build(BuildContext context) {
    final current = _data?['current'] as Map?;
    final job = _data?['job'] as Map?;
    final confirmed = _data?['last_confirmed'] as Map?;
    final mismatch = _data?['version_mismatch'] == true ||
        (_buildNumber(current) > 0 && _confirmedBuild > _buildNumber(current));
    final release = _availableRelease;
    final history =
        ((_data?['history'] as List?) ?? const []).whereType<Map>().toList();
    final state = job?['state']?.toString();
    final active = _activeStates.contains(state);
    final deferReason =
        (job?['defer_reason'] ?? job?['reason'] ?? job?['message'])?.toString();
    final progressVal = ((job?['progress'] as num?) ?? 0).clamp(0, 100);
    final errorCode = job?['error']?.toString();
    final (statusBg, statusFg, statusIcon) = _statusStyle(state);
    final currentBuild = current?['build_number'];

    return Scaffold(
      backgroundColor: NemoTheme.surfaceSoft,
      appBar: AppBar(
        title: const Text('Cập nhật firmware'),
        actions: [
          IconButton(
            tooltip: 'Kiểm tra lại',
            onPressed: _refresh,
            icon: const Icon(CupertinoIcons.arrow_clockwise, size: 20),
          ),
        ],
      ),
      body: RefreshIndicator(
        onRefresh: _refresh,
        child: ListView(
          padding: const EdgeInsets.fromLTRB(16, 16, 16, 28),
          children: [
            // Device & current firmware summary
            Container(
              padding: const EdgeInsets.all(16),
              decoration: BoxDecoration(
                color: NemoTheme.canvas,
                borderRadius: BorderRadius.circular(18),
                border: Border.all(color: NemoTheme.border),
              ),
              child: Row(
                children: [
                  Container(
                    width: 46,
                    height: 46,
                    decoration: BoxDecoration(
                      color: NemoTheme.obsidian,
                      borderRadius: BorderRadius.circular(14),
                    ),
                    child: const Icon(
                      CupertinoIcons.device_desktop,
                      color: Colors.white,
                      size: 22,
                    ),
                  ),
                  const SizedBox(width: 14),
                  Expanded(
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.start,
                      children: [
                        Text(
                          widget.deviceId,
                          style: const TextStyle(
                            fontSize: 16,
                            fontWeight: FontWeight.w800,
                            color: NemoTheme.ink,
                          ),
                        ),
                        const SizedBox(height: 4),
                        const Text(
                          'Phiên bản hiện tại',
                          style: TextStyle(
                            fontSize: 12.5,
                            color: NemoTheme.inkMuted,
                          ),
                        ),
                        const SizedBox(height: 2),
                        Text(
                          current?['version'] != null
                              ? '${current!['version']}${currentBuild != null ? ' (build $currentBuild)' : ''}'
                              : 'Chưa nhận thông tin OTA từ thiết bị',
                          style: const TextStyle(
                            fontSize: 14,
                            fontWeight: FontWeight.w600,
                            color: NemoTheme.ink,
                          ),
                        ),
                      ],
                    ),
                  ),
                ],
              ),
            ),

            if (_error != null) ...[
              const SizedBox(height: 12),
              Container(
                padding: const EdgeInsets.all(14),
                decoration: BoxDecoration(
                  color: NemoTheme.dangerSoft,
                  borderRadius: BorderRadius.circular(14),
                  border: Border.all(
                      color: NemoTheme.danger.withValues(alpha: 0.3)),
                ),
                child: Row(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    const Icon(
                      CupertinoIcons.wifi_exclamationmark,
                      color: NemoTheme.danger,
                      size: 19,
                    ),
                    const SizedBox(width: 10),
                    Expanded(
                      child: Text(
                        _error!,
                        style: const TextStyle(
                          color: NemoTheme.danger,
                          fontSize: 13,
                        ),
                      ),
                    ),
                  ],
                ),
              ),
            ],

            // Active or recent job status card
            if (job != null) ...[
              const SizedBox(height: 14),
              Container(
                padding: const EdgeInsets.all(16),
                decoration: BoxDecoration(
                  color: NemoTheme.canvas,
                  borderRadius: BorderRadius.circular(18),
                  border: Border.all(
                    color: active ? NemoTheme.accent : NemoTheme.border,
                    width: active ? 1.5 : 1,
                  ),
                ),
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Row(
                      children: [
                        Container(
                          width: 34,
                          height: 34,
                          decoration: BoxDecoration(
                            color: statusBg,
                            borderRadius: BorderRadius.circular(10),
                          ),
                          child: Icon(statusIcon, size: 19, color: statusFg),
                        ),
                        const SizedBox(width: 10),
                        Expanded(
                          child: Column(
                            crossAxisAlignment: CrossAxisAlignment.start,
                            children: [
                              Text(
                                _stateLabels[state] ?? 'Đang chờ trạng thái',
                                style: const TextStyle(
                                  fontWeight: FontWeight.w700,
                                  fontSize: 14.5,
                                  color: NemoTheme.ink,
                                ),
                              ),
                              const SizedBox(height: 2),
                              Text(
                                'Phiên bản mục tiêu: ${job['version'] ?? '—'}',
                                style: const TextStyle(
                                  fontSize: 12.5,
                                  color: NemoTheme.inkMuted,
                                ),
                              ),
                            ],
                          ),
                        ),
                        _buildStatusBadge(state),
                      ],
                    ),
                    if (active) ...[
                      const SizedBox(height: 14),
                      ClipRRect(
                        borderRadius: BorderRadius.circular(999),
                        child: LinearProgressIndicator(
                          minHeight: 7,
                          color: NemoTheme.accent,
                          backgroundColor: NemoTheme.surfaceSoft,
                          value: (state == 'downloading' && progressVal > 0)
                              ? progressVal / 100.0
                              : null,
                        ),
                      ),
                      if (state == 'downloading') ...[
                        const SizedBox(height: 6),
                        Text(
                          'Đã tải & ghi: ${progressVal.toStringAsFixed(0)}%',
                          style: const TextStyle(
                            fontSize: 12,
                            fontWeight: FontWeight.w600,
                            color: NemoTheme.accentDeep,
                          ),
                        ),
                      ],
                    ],
                    if (_stateHints[state] != null) ...[
                      const SizedBox(height: 10),
                      Text(
                        _stateHints[state]!,
                        style: const TextStyle(
                          fontSize: 12.5,
                          color: NemoTheme.inkMuted,
                          height: 1.4,
                        ),
                      ),
                    ],
                    if (state == 'rolled_back') ...[
                      const SizedBox(height: 12),
                      Container(
                        padding: const EdgeInsets.all(12),
                        decoration: BoxDecoration(
                          color: NemoTheme.warnBg,
                          borderRadius: BorderRadius.circular(12),
                          border: Border.all(color: NemoTheme.warnBorder),
                        ),
                        child: const Text(
                          'Bản firmware mới không vượt qua bước tự kiểm tra sau khi khởi động lại. '
                          'Thiết bị đã tự động quay về khe firmware ổn định trước đó và sẽ không tự thử lại bản này.',
                          style: TextStyle(
                            fontSize: 12.5,
                            color: NemoTheme.warnInk,
                            height: 1.4,
                          ),
                        ),
                      ),
                    ],
                    if (deferReason != null && deferReason.isNotEmpty) ...[
                      const SizedBox(height: 10),
                      Container(
                        padding: const EdgeInsets.all(10),
                        decoration: BoxDecoration(
                          color: NemoTheme.warnBg,
                          borderRadius: BorderRadius.circular(10),
                          border: Border.all(color: NemoTheme.warnBorder),
                        ),
                        child: Row(
                          children: [
                            const Icon(
                              CupertinoIcons.clock,
                              size: 16,
                              color: NemoTheme.warnInk,
                            ),
                            const SizedBox(width: 8),
                            Expanded(
                              child: Text(
                                'Lý do tạm hoãn: $deferReason',
                                style: const TextStyle(
                                  fontSize: 12.5,
                                  color: NemoTheme.warnInk,
                                ),
                              ),
                            ),
                          ],
                        ),
                      ),
                    ],
                    if (errorCode != null && errorCode.isNotEmpty) ...[
                      const SizedBox(height: 10),
                      Text(
                        'Mã lỗi: $errorCode',
                        style: const TextStyle(
                          fontSize: 12.5,
                          fontWeight: FontWeight.w600,
                          color: NemoTheme.danger,
                        ),
                      ),
                    ],
                  ],
                ),
              ),
            ],

            if (mismatch) ...[
              const SizedBox(height: 14),
              Card(
                child: ListTile(
                  leading: Icon(CupertinoIcons.exclamationmark_triangle,
                      color: Theme.of(context).colorScheme.error),
                  title: const Text('Phiên bản cần đối chiếu'),
                  subtitle: Text(
                      'Thiết bị báo ${current?['version'] ?? "không rõ"}, thấp hơn bản OTA đã xác nhận ${confirmed?['version'] ?? job?['version'] ?? ""}. Bản đã xác nhận sẽ không được đề xuất lặp lại.'),
                ),
              ),
            ],

            // Available release card
            if (release != null) ...[
              const SizedBox(height: 14),
              Container(
                padding: const EdgeInsets.all(16),
                decoration: BoxDecoration(
                  color: NemoTheme.canvas,
                  borderRadius: BorderRadius.circular(18),
                  border: Border.all(color: NemoTheme.border),
                ),
                child: Column(
                  crossAxisAlignment: CrossAxisAlignment.start,
                  children: [
                    Row(
                      children: [
                        Expanded(
                          child: Text(
                            'Bản cập nhật ${release['version'] ?? ''}',
                            style: const TextStyle(
                              fontSize: 17,
                              fontWeight: FontWeight.w800,
                              color: NemoTheme.ink,
                            ),
                          ),
                        ),
                        Container(
                          padding: const EdgeInsets.symmetric(
                            horizontal: 10,
                            vertical: 4,
                          ),
                          decoration: BoxDecoration(
                            color: NemoTheme.accentSoft,
                            borderRadius: BorderRadius.circular(999),
                          ),
                          child: Text(
                            _formatSizeMb(release['size']),
                            style: const TextStyle(
                              fontSize: 11.5,
                              fontWeight: FontWeight.w700,
                              color: NemoTheme.accentDeep,
                            ),
                          ),
                        ),
                      ],
                    ),
                    if (release['build_number'] != null) ...[
                      const SizedBox(height: 4),
                      Text(
                        'Build #${release['build_number']}',
                        style: const TextStyle(
                          fontSize: 12.5,
                          color: NemoTheme.inkMuted,
                        ),
                      ),
                    ],
                    if ((release['notes'] as String?)?.isNotEmpty == true) ...[
                      const SizedBox(height: 12),
                      Container(
                        width: double.infinity,
                        padding: const EdgeInsets.all(12),
                        decoration: BoxDecoration(
                          color: NemoTheme.surfaceSoft,
                          borderRadius: BorderRadius.circular(12),
                        ),
                        child: Text(
                          release['notes'] as String,
                          style: const TextStyle(
                            fontSize: 13,
                            color: NemoTheme.ink,
                            height: 1.45,
                          ),
                        ),
                      ),
                    ],
                    const SizedBox(height: 14),
                    SizedBox(
                      width: double.infinity,
                      child: FilledButton.icon(
                        onPressed: active || _submitting || _error != null
                            ? null
                            : () => _approve(release),
                        icon: const Icon(
                          CupertinoIcons.arrow_down_circle,
                          size: 18,
                        ),
                        label: Text(
                          _submitting
                              ? 'Đang gửi yêu cầu...'
                              : active
                                  ? 'Đang trong tiến trình cập nhật'
                                  : 'Cập nhật ngay',
                        ),
                      ),
                    ),
                  ],
                ),
              ),
            ] else if (current != null && !active && !mismatch) ...[
              const SizedBox(height: 14),
              Container(
                padding: const EdgeInsets.all(16),
                decoration: BoxDecoration(
                  color: NemoTheme.goodSoft,
                  borderRadius: BorderRadius.circular(16),
                ),
                child: const Row(
                  children: [
                    Icon(
                      CupertinoIcons.checkmark_circle_fill,
                      color: NemoTheme.good,
                      size: 20,
                    ),
                    SizedBox(width: 10),
                    Expanded(
                      child: Text(
                        'Thiết bị đang ở phiên bản được phép mới nhất.',
                        style: TextStyle(
                          color: NemoTheme.good,
                          fontWeight: FontWeight.w600,
                          fontSize: 13.5,
                        ),
                      ),
                    ),
                  ],
                ),
              ),
            ],

            // History list
            if (history.length > 1) ...[
              const SizedBox(height: 20),
              const Text(
                'Lịch sử cập nhật',
                style: TextStyle(
                  fontSize: 16,
                  fontWeight: FontWeight.w800,
                  color: NemoTheme.ink,
                ),
              ),
              const SizedBox(height: 10),
              for (final previous in history.skip(1)) ...[
                Container(
                  margin: const EdgeInsets.only(bottom: 8),
                  padding: const EdgeInsets.symmetric(
                    horizontal: 14,
                    vertical: 12,
                  ),
                  decoration: BoxDecoration(
                    color: NemoTheme.canvas,
                    borderRadius: BorderRadius.circular(14),
                    border: Border.all(color: NemoTheme.border),
                  ),
                  child: Row(
                    children: [
                      Expanded(
                        child: Column(
                          crossAxisAlignment: CrossAxisAlignment.start,
                          children: [
                            Text(
                              previous['version']?.toString() ?? '—',
                              style: const TextStyle(
                                fontWeight: FontWeight.w700,
                                fontSize: 14,
                                color: NemoTheme.ink,
                              ),
                            ),
                            const SizedBox(height: 2),
                            Text(
                              _stateLabels[previous['state']] ??
                                  'Đang chờ trạng thái',
                              style: const TextStyle(
                                fontSize: 12.5,
                                color: NemoTheme.inkMuted,
                              ),
                            ),
                          ],
                        ),
                      ),
                      _buildStatusBadge(previous['state']?.toString()),
                    ],
                  ),
                ),
              ],
            ],

            if (_data == null && _error == null)
              const Padding(
                padding: EdgeInsets.only(top: 40),
                child: Center(child: CircularProgressIndicator()),
              ),
          ],
        ),
      ),
    );
  }
}
