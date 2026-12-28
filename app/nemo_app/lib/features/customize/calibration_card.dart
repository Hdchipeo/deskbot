import 'dart:async';
import 'package:flutter/material.dart';
import '../../core/theme/nemo_theme.dart';

class CalibrationCard extends StatefulWidget {
  const CalibrationCard(
      {super.key, required this.connected, required this.send});
  final bool connected;
  final Future<Map<String, dynamic>> Function(Map<String, dynamic>) send;

  @override
  State<CalibrationCard> createState() => _CalibrationCardState();
}

class _CalibrationCardState extends State<CalibrationCard>
    with AutomaticKeepAliveClientMixin {
  // Keep the heartbeat alive when the card scrolls outside the viewport.
  @override
  bool get wantKeepAlive => true;

  Timer? _poll;
  int? _session;
  int _request = 0;
  bool _running = false, _stopping = false, _passed = false;
  String? _message;

  @override
  void dispose() {
    _poll?.cancel();
    super.dispose();
  }

  @override
  void didUpdateWidget(CalibrationCard old) {
    super.didUpdateWidget(old);
    if (!widget.connected) {
      _poll?.cancel();
      ++_request;
      _running = _stopping = false;
    } else if (!old.connected && _session != null) {
      _running = true;
      _poll = Timer(Duration.zero, () => _send('status'));
    }
  }

  Future<void> _send(String action) async {
    if (!mounted || !widget.connected) return;
    _poll?.cancel();
    final request = ++_request;
    setState(() {
      _running = true;
      _passed = false;
      if (action == 'start') {
        _session = null;
        _message = 'Đang kết nối với Nemo…';
      } else if (action == 'cancel') {
        _stopping = true;
        _message = 'Đang yêu cầu dừng…';
      }
    });
    try {
      final reply = await widget.send({
        'action': action,
        if (_session != null) 'session': _session,
      }).timeout(const Duration(seconds: 3));
      if (!mounted || request != _request) return;
      final data = reply['data'];
      if (reply['ok'] != true ||
          data is! Map ||
          data['session'] is! int ||
          data['running'] is! bool ||
          data['message'] is! String ||
          (_session != null && data['session'] != _session)) {
        setState(() {
          _running = _stopping = false;
          _session = null;
          final error = reply['error'];
          _message = error is String &&
                  (error.startsWith('Nemo') || error.startsWith('Phiên'))
              ? error
              : 'Không thể hiệu chuẩn. Kiểm tra kết nối và phiên bản firmware của Nemo.';
        });
        return;
      }
      setState(() {
        _running = data['running'] == true;
        _session = _running ? data['session'] as int : null;
        _passed = data['servo_ok'] == true && data['saved'] == true;
        if (!_running) _stopping = false;
        final seconds = data['seconds'];
        _message = _stopping
            ? 'Đang dừng…'
            : (data['message'] as String).replaceAll('\n', ' ');
        if (seconds is int && seconds > 0 && !_stopping) {
          _message = '$_message Bắt đầu sau $seconds giây.';
        }
        if (data['locked'] == true) {
          _message =
              '$_message Servo đã khóa. Kiểm tra vật cản và đặt lại mốc ở IMU → Servo trên Nemo.';
        }
      });
      if (_running) {
        _poll = Timer(const Duration(milliseconds: 600), () => _send('status'));
      }
    } catch (_) {
      if (!mounted || request != _request) return;
      setState(() {
        _running = _stopping = false;
        _message =
            'Chưa nhận được phản hồi. Kiểm tra màn hình Nemo trước khi thử lại.';
      });
    }
  }

  @override
  Widget build(BuildContext context) {
    super.build(context);
    final colors = context.nemoColors;
    final canStop = _running && _session != null && !_stopping;
    return Card(
      child: Padding(
        padding: const EdgeInsets.all(18),
        child:
            Column(crossAxisAlignment: CrossAxisAlignment.stretch, children: [
          Text('Hiệu chuẩn IMU và kiểm tra servo',
              style: TextStyle(
                  fontSize: 18,
                  fontWeight: FontWeight.w700,
                  color: colors.textPrimary)),
          const SizedBox(height: 8),
          Text(
              !widget.connected
                  ? 'Kết nối với Nemo để hiệu chuẩn.'
                  : _message ??
                      'Đặt Nemo trên bàn phẳng, để đầu xoay tự do. Nemo sẽ đếm ngược 3 giây trước khi đo.',
              style: TextStyle(
                  height: 1.4,
                  color: _passed ? colors.successInk : colors.textSecondary)),
          const SizedBox(height: 14),
          FilledButton.icon(
            onPressed: !widget.connected || (_running && !canStop)
                ? null
                : () => _send(_running
                    ? 'cancel'
                    : _session != null
                        ? 'status'
                        : 'start'),
            icon: Icon(_running ? Icons.stop_rounded : Icons.tune_rounded),
            label: Text(_running
                ? (_stopping ? 'Đang dừng…' : 'Dừng')
                : _session != null
                    ? 'Xem trạng thái'
                    : 'Hiệu chuẩn'),
          ),
        ]),
      ),
    );
  }
}
