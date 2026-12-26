import 'package:flutter/cupertino.dart';

/// Human-readable Vietnamese catalog & search helpers for Deskbot-2 library50 scenarios.
///
/// Mirrors `scenarios/catalog.library50.json` so the app shows friendly titles
/// instead of raw IDs like `greet_hello__v1`.
class ScenarioCatalog {
  const ScenarioCatalog._();

  static const Map<String, String> _titles = {
    // Conversation & Social
    'greet_hello__v1': 'Chào và vẫy tay',
    'greet_hello': 'Chào và vẫy tay',
    'say_goodbye__v1': 'Vẫy chào tạm biệt',
    'say_goodbye': 'Vẫy chào tạm biệt',
    'agree_yes__v1': 'Gật đầu đồng ý',
    'agree_yes': 'Gật đầu đồng ý',
    'disagree_no__v1': 'Lắc đầu từ chối nhẹ',
    'disagree_no': 'Lắc đầu từ chối nhẹ',
    'listen_attentive__v1': 'Lắng nghe chăm chú',
    'listen_attentive': 'Lắng nghe chăm chú',
    'think_deep__v1': 'Suy nghĩ rồi trả lời',
    'think_deep': 'Suy nghĩ rồi trả lời',
    'curious_ask__v1': 'Tò mò và hỏi lại',
    'curious_ask': 'Tò mò và hỏi lại',
    'explain_search__v1': 'Tra cứu thông tin',
    'explain_search': 'Tra cứu thông tin',
    'explain_tech__v1': 'Giải thích từng bước',
    'explain_tech': 'Giải thích từng bước',
    'eureka_idea__v1': 'Nảy ra ý tưởng',
    'eureka_idea': 'Nảy ra ý tưởng',
    'comfort_empathy__v1': 'An ủi người dùng',
    'comfort_empathy': 'An ủi người dùng',
    'motivate_cheer__v1': 'Động viên và cổ vũ',
    'motivate_cheer': 'Động viên và cổ vũ',
    'tell_joke__v1': 'Kể chuyện vui',
    'tell_joke': 'Kể chuyện vui',
    'celebrate_win__v1': 'Vỗ tay chúc mừng',
    'celebrate_win': 'Vỗ tay chúc mừng',
    'apologize_oops__v1': 'Xin lỗi và làm hòa',
    'apologize_oops': 'Xin lỗi và làm hòa',

    // Daily & Utility
    'morning_wakeup__v1': 'Thức dậy và vươn vai',
    'morning_wakeup': 'Thức dậy và vươn vai',
    'drink_water__v1': 'Nhắc uống nước',
    'drink_water': 'Nhắc uống nước',
    'stretch_break__v1': 'Nghỉ và giãn người',
    'stretch_break': 'Nghỉ và giãn người',
    'pomodoro_focus__v1': 'Tập trung với Pomodoro',
    'pomodoro_focus': 'Tập trung với Pomodoro',
    'battery_charge__v1': 'Nhận biết đang sạc',
    'battery_charge': 'Nhận biết đang sạc',

    // Weather
    'weather_rainy__v1': 'Trời mưa và che ô',
    'weather_rainy': 'Trời mưa và che ô',
    'weather_sunny__v1': 'Nắng và quạt mát',
    'weather_sunny': 'Nắng và quạt mát',

    // Games
    'game_coin_flip__v1': 'Tung và hứng đồng xu',
    'game_coin_flip': 'Tung và hứng đồng xu',
    'game_dice_roll__v1': 'Lắc và tung xúc xắc',
    'game_dice_roll': 'Lắc và tung xúc xắc',
    'game_rps_play__v1': 'Oẳn tù tì',
    'game_rps_play': 'Oẳn tù tì',
    'game_peekaboo__v1': 'Ú òa bằng hai tay',
    'game_peekaboo': 'Ú òa bằng hai tay',
    'game_pet_play__v1': 'Chơi với thú cưng',
    'game_pet_play': 'Chơi với thú cưng',

    // Emotion expressions
    'emo_love_mode__v1': 'Gửi trái tim',
    'emo_love_mode': 'Gửi trái tim',
    'emo_cool_swagger__v1': 'Tạo dáng tự tin',
    'emo_cool_swagger': 'Tạo dáng tự tin',
    'emo_scared_spook__v1': 'Giật mình rồi bình tĩnh',
    'emo_scared_spook': 'Giật mình rồi bình tĩnh',
    'emo_silly_goof__v1': 'Làm trò tinh nghịch',
    'emo_silly_goof': 'Làm trò tinh nghịch',

    // Music
    'mus_lofi_study__v1': 'Chill theo nhạc lofi',
    'mus_lofi_study': 'Chill theo nhạc lofi',
    'mus_acoustic__v1': 'Gảy đàn acoustic',
    'mus_acoustic': 'Gảy đàn acoustic',
    'mus_edm_rave__v1': 'DJ theo nhạc EDM',
    'mus_edm_rave': 'DJ theo nhạc EDM',
    'mus_synthwave__v1': 'Chơi synthwave',
    'mus_synthwave': 'Chơi synthwave',

    // Holiday
    'hol_tet_vn__v1': 'Chúc Tết và tặng lì xì',
    'hol_tet_vn': 'Chúc Tết và tặng lì xì',
    'hol_mid_autumn__v1': 'Rước đèn Trung thu',
    'hol_mid_autumn': 'Rước đèn Trung thu',
    'hol_christmas__v1': 'Mở quà Giáng sinh',
    'hol_christmas': 'Mở quà Giáng sinh',
    'hol_halloween__v1': 'Trò Halloween',
    'hol_halloween': 'Trò Halloween',

    // Special & Acting
    'pixel_pet_parade': 'Đoàn thú cưng đi qua',
    'act_breakfast': 'Ăn sáng và nhấp trà',
    'act_bartender': 'Bartender pha đồ uống',
    'act_fishing': 'Quăng cần và kéo cá',
    'act_camping': 'Nhóm lửa và nướng đồ ăn',
    'act_gaming': 'Chơi game rồi bị phát hiện',
    'act_read_work': 'Đọc sách rồi gõ bàn phím',
    'act_painting': 'Vẽ tranh trên giá vẽ',
    'act_sleep_poke': 'Ngủ và bị đánh thức',
    'act_birthday': 'Nâng bánh và thổi nến',
    'act_magic': 'Đũa phép và bóng bay',

    // Minion singing performances
    'sing_pop': 'Ca sĩ Pop',
    'sing_acoustic': 'Guitar Acoustic',
    'sing_acappella': 'Hòa âm A Cappella',
    'sing_rap': 'Rap Battle',
    'sing_cover': 'Ballad Cover',
    'sing_edm': 'Lễ hội EDM',
    'sing_reggae': 'Reggae Sunshine',
    'sing_jazz': 'Jazz Swing',
    'sing_rock': 'Ngôi sao Rock',
  };

  static final RegExp _versionSuffixRe = RegExp(r'__v\d+$', caseSensitive: false);
  static final RegExp _rawSnakeRe = RegExp(r'^[a-z0-9]+(_+[a-z0-9]+)+$');

  /// Returns a readable Vietnamese title for [rawName].
  ///
  /// Prefers [serverTitle] when present and not formatted as a raw snake_case ID.
  static String displayTitle(String rawName, {String? serverTitle}) {
    final trimmedServer = serverTitle?.trim();
    if (trimmedServer != null &&
        trimmedServer.isNotEmpty &&
        !_rawSnakeRe.hasMatch(trimmedServer)) {
      return trimmedServer;
    }

    final key = rawName.trim().toLowerCase();
    final exact = _titles[key];
    if (exact != null) return exact;

    final base = key.replaceFirst(_versionSuffixRe, '');
    final byBase = _titles[base];
    if (byBase != null) return byBase;

    return _humanizeFallback(base);
  }

  static String _humanizeFallback(String raw) {
    final cleaned = raw.replaceAll(RegExp(r'_+'), ' ').trim();
    if (cleaned.isEmpty) return raw;
    return cleaned.split(' ').where((w) => w.isNotEmpty).map((w) {
      if (w.length == 1) return w.toUpperCase();
      return '${w[0].toUpperCase()}${w.substring(1)}';
    }).join(' ');
  }

  /// Removes Vietnamese diacritics and lowercases for forgiving search.
  static String foldDiacritics(String input) {
    var s = input.toLowerCase();
    const replacements = <String, String>{
      'a': 'àáạảãâầấậẩẫăằắặẳẵ',
      'e': 'èéẹẻẽêềếệểễ',
      'i': 'ìíịỉĩ',
      'o': 'òóọỏõôồốộổỗơờớợởỡ',
      'u': 'ùúụủũưừứựửữ',
      'y': 'ỳýỵỷỹ',
      'd': 'đ',
    };
    replacements.forEach((plain, chars) {
      for (var i = 0; i < chars.length; i++) {
        s = s.replaceAll(chars[i], plain);
      }
    });
    return s;
  }

  /// Returns an appropriate icon for a scenario category badge.
  static IconData categoryIcon(String category) {
    final c = category.toLowerCase();
    if (c.contains('music') || c.contains('dance')) return CupertinoIcons.music_note_2;
    if (c.contains('holiday')) return CupertinoIcons.gift;
    if (c.contains('food')) return CupertinoIcons.flame;
    if (c.contains('relax') || c.contains('calm') || c.contains('sleep')) {
      return CupertinoIcons.moon_stars;
    }
    if (c.contains('work')) return CupertinoIcons.briefcase;
    if (c.contains('weather')) return CupertinoIcons.cloud_sun;
    if (c.contains('utility')) return CupertinoIcons.wrench;
    if (c.contains('idle') || c.contains('play') || c.contains('game')) {
      return CupertinoIcons.sparkles;
    }
    return CupertinoIcons.play_rectangle;
  }
}
