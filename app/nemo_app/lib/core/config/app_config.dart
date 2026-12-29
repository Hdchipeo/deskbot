import 'package:flutter/foundation.dart';

/// Static environment configuration for App Nemo.
class AppConfig {
  const AppConfig._();

  static const webMount = String.fromEnvironment(
    'NEMO_WEB_MOUNT',
    defaultValue: '/app/',
  );

  static const String _apiUrlEnv = String.fromEnvironment('NEMO_API_URL');
  static const String _wsUrlEnv = String.fromEnvironment('NEMO_WS_URL');

  static const String apiBaseUrl = String.fromEnvironment(
    'NEMO_API_URL',
    defaultValue: 'https://deskbot-api.chotdiy.store',
  );

  static const String wsBaseUrl = String.fromEnvironment(
    'NEMO_WS_URL',
    defaultValue: 'wss://deskbot-api.chotdiy.store',
  );

  static const String mcpHubUrl = String.fromEnvironment(
    'NEMO_MCP_HUB_URL',
    defaultValue: 'https://mcp.chotdiy.store',
  );

  static bool get _useSameOriginWeb {
    if (!kIsWeb) return false;
    final host = Uri.base.host;
    return host == 'nemo.chotdiy.store' ||
        host == 'deskbot-api.chotdiy.store' ||
        host == 'staging-nemo.chotdiy.store' ||
        host == 'staging-api.chotdiy.store';
  }

  static String get resolvedApiBaseUrl {
    if (_apiUrlEnv.isNotEmpty || !_useSameOriginWeb) return apiBaseUrl;
    final base = Uri.base;
    final port = base.hasPort &&
            !((base.scheme == 'https' && base.port == 443) ||
                (base.scheme == 'http' && base.port == 80))
        ? ':${base.port}'
        : '';
    return '${base.scheme}://${base.host}$port';
  }

  static String get resolvedWsBaseUrl {
    if (_wsUrlEnv.isNotEmpty || !_useSameOriginWeb) return wsBaseUrl;
    final base = Uri.base;
    final wsScheme = base.scheme == 'https' ? 'wss' : 'ws';
    final port = base.hasPort &&
            !((base.scheme == 'https' && base.port == 443) ||
                (base.scheme == 'http' && base.port == 80))
        ? ':${base.port}'
        : '';
    return '$wsScheme://${base.host}$port';
  }

  static const Duration connectTimeout = Duration(seconds: 12);
  static const Duration receiveTimeout = Duration(seconds: 15);
  static const Duration rpcTimeout = Duration(seconds: 8);
  static const Duration wsHeartbeatInterval = Duration(seconds: 15);

  /// Release gate for unreleased Graphics V2 consumer UI.
  /// Both a release/admin flag AND device capability (`graphics_v2_enabled`)
  /// are required before exposing Graphics V2 tabs or metadata.
  static const bool graphicsV2ConsumerRelease = bool.fromEnvironment(
    'NEMO_GRAPHICS_V2_RELEASE',
    defaultValue: false,
  );
  static const bool graphicsV2AdminPreview = bool.fromEnvironment(
    'NEMO_GRAPHICS_V2_ADMIN_PREVIEW',
    defaultValue: false,
  );

  /// Feature flag for v1.2 English Reply Suggestions above the chat composer.
  /// Production defaults OFF until explicit owner approval; isolated beta builds
  /// opt in with `--dart-define=NEMO_ENGLISH_REPLY_SUGGESTIONS=true`.
  static const bool englishReplySuggestionsEnabled = bool.fromEnvironment(
    'NEMO_ENGLISH_REPLY_SUGGESTIONS',
    defaultValue: false,
  );
}
