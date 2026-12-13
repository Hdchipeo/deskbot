/// Static environment configuration for App Nemo.
class AppConfig {
  const AppConfig._();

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

  static const Duration connectTimeout = Duration(seconds: 12);
  static const Duration receiveTimeout = Duration(seconds: 15);
  static const Duration rpcTimeout = Duration(seconds: 8);
  static const Duration wsHeartbeatInterval = Duration(seconds: 15);
}
