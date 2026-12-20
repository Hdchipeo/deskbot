import 'dart:convert';
import 'dart:typed_data';
import 'dart:ui' as ui;

import 'package:file_selector/file_selector.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/providers/app_providers.dart';

// One panel per authenticated device. No global song/cover cache.
class LyricsPanel extends ConsumerStatefulWidget {
  const LyricsPanel({super.key, required this.deviceId});
  final String deviceId;
  @override
  ConsumerState<LyricsPanel> createState() => _LyricsPanelState();
}

class _LyricsPanelState extends ConsumerState<LyricsPanel> {
  bool? enabled;
  bool? search;
  bool busy = false;
  String title = '';
  String artist = '';
  int generation = -1;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addPostFrameCallback((_) {
      if (mounted) _call({'action': 'get'}, silent: true);
    });
  }

  bool get current =>
      mounted &&
      ref.read(deviceControllerProvider).activeDeviceId == widget.deviceId;

  void _message(String message) {
    if (current) {
      ScaffoldMessenger.of(context)
          .showSnackBar(SnackBar(content: Text(message)));
    }
  }

  Future<void> _call(Map<String, dynamic> params, {bool silent = false}) async {
    if (!current || busy) return;
    setState(() => busy = true);
    try {
      final response = await ref
          .read(deviceControllerProvider.notifier)
          .sendRpc('lyrics_config', params: params);
      if (!current) return;
      final data = response['data'];
      if (response['ok'] == false || data is! Map || data['enabled'] is! bool) {
        throw const FormatException();
      }
      setState(() {
        enabled = data['enabled'] as bool;
        search = data['search'] as bool?;
        title = data['title'] as String? ?? '';
        artist = data['artist'] as String? ?? '';
        generation = (data['generation'] as num?)?.toInt() ?? -1;
      });
      if (params['action'] == 'load') _message('Đã gửi cho bài đang phát');
    } catch (_) {
      if (!silent) {
        _message('Kiểm tra kết nối, bài đang phát và định dạng tệp.');
      }
    } finally {
      if (current) setState(() => busy = false);
    }
  }

  Future<void> _import(bool lyrics) async {
    final params = <String, dynamic>{
      'action': 'load',
      'title': title,
      'artist': artist,
      'generation': generation
    };
    try {
      final file = await openFile(acceptedTypeGroups: [
        lyrics
            ? const XTypeGroup(
                label: 'LRC',
                extensions: ['lrc', 'txt'],
                uniformTypeIdentifiers: ['public.data'])
            : const XTypeGroup(
                label: 'Ảnh bìa',
                extensions: ['jpg', 'jpeg', 'png'],
                uniformTypeIdentifiers: ['public.jpeg', 'public.png'])
      ]);
      if (file == null || !current) return;
      final limit = lyrics ? 32768 : 8 * 1024 * 1024;
      if (await file.length() > limit) throw const FormatException();
      final bytes = await file.readAsBytes();
      if (bytes.length > limit || bytes.isEmpty) throw const FormatException();
      if (lyrics) {
        final text = utf8.decode(bytes);
        if (text.contains('\u0000')) throw const FormatException();
        params['lrc'] = text;
      } else {
        params['cover565'] = await cover565(bytes);
      }
      if (current) await _call(params);
    } catch (_) {
      _message(lyrics
          ? 'Chọn LRC UTF-8 tối đa 32 KiB.'
          : 'Chọn ảnh JPG hoặc PNG tối đa 8 MiB.');
    }
  }

  @override
  Widget build(BuildContext context) {
    final available = enabled != null && !busy;
    final load = available && title.isNotEmpty && generation >= 0;
    return Column(children: [
      SwitchListTile(
          contentPadding: EdgeInsets.zero,
          title: const Text('Lời bài hát trên Deskbot',
              style: TextStyle(fontWeight: FontWeight.w600)),
          subtitle: Text(enabled == null
              ? 'Cần firmware hỗ trợ lời bài hát'
              : title.isEmpty
                  ? 'Phát nhạc và làm mới để thêm lời hoặc bìa'
                  : [title, artist].where((s) => s.isNotEmpty).join(' · ')),
          value: enabled ?? false,
          onChanged:
              available ? (v) => _call({'action': 'set', 'enabled': v}) : null),
      if (search != null)
        SwitchListTile(
          contentPadding: EdgeInsets.zero,
          title: const Text('Tự tìm lời và ảnh bìa'),
          subtitle: const Text(
              'Deskbot Cloud tra cứu tên bài, nghệ sĩ và album qua LRCLIB, iTunes và Deezer. '
              'Chỉ tìm lời khi bật hiển thị lời. Áp dụng riêng cho bo này.'),
          value: search!,
          onChanged: available
              ? (v) => _call({'action': 'search', 'enabled': v})
              : null,
        ),
      Wrap(spacing: 6, children: [
        TextButton.icon(
            onPressed: busy ? null : () => _call({'action': 'get'}),
            icon: const Icon(Icons.refresh),
            label: const Text('Làm mới')),
        TextButton(
            onPressed: load ? () => _import(true) : null,
            child: const Text('Thêm LRC')),
        TextButton(
            onPressed: load ? () => _import(false) : null,
            child: const Text('Ảnh bìa')),
      ]),
      if (load)
        const Text(
            'Tệp chỉ dùng cho bài hiện tại và được gửi qua Cloud đến Deskbot đã chọn.',
            style: TextStyle(fontSize: 12))
    ]);
  }
}

Future<String> cover565(Uint8List file) async {
  final codec =
      await ui.instantiateImageCodec(file, targetWidth: 52, targetHeight: 52);
  try {
    final frame = await codec.getNextFrame();
    try {
      final bytes =
          await frame.image.toByteData(format: ui.ImageByteFormat.rawRgba);
      if (bytes == null || bytes.lengthInBytes != 52 * 52 * 4) {
        throw const FormatException();
      }
      final out = ByteData(52 * 52 * 2);
      for (int i = 0; i < 52 * 52; i++) {
        final rgb = ((bytes.getUint8(4 * i) >> 3) << 11) |
            ((bytes.getUint8(4 * i + 1) >> 2) << 5) |
            (bytes.getUint8(4 * i + 2) >> 3);
        out.setUint16(2 * i, rgb, Endian.little);
      }
      return base64Encode(out.buffer.asUint8List());
    } finally {
      frame.image.dispose();
    }
  } finally {
    codec.dispose();
  }
}
