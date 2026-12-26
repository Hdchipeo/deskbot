# Nemo App (Flutter — Android & iOS)

Companion app for **Deskbot-2** (`Nemo`).

## macOS Bootstrap (First-Time Setup)

Because the Flutter SDK is not yet installed in the build environment where Phase 0 was scaffolded, run the commands below once after installing Flutter 3.x:

```sh
# 1. Install Flutter SDK (macOS Homebrew or official bundle)
brew install --cask flutter
flutter doctor

# 2. Generate native android/ and ios/ platform runners around this scaffold
cd app/nemo_app
flutter create . --platforms=android,ios --org store.chotdiy.nemo --project-name nemo_app

# 3. Fetch packages & analyze
flutter pub get
flutter analyze

# 4. Run on Android device or iOS Simulator
flutter run
```

## Module Layout

- `lib/core/config/` — Backend URLs (`deskbot-api.chotdiy.store`) and timeouts.
- `lib/core/theme/` — AMOLED dark theme matching Deskbot-2 (`#26D9FF` cyan accent).
- `lib/core/models/` — Typed models for Users, Devices, Schedules, Memories, Notifications, and Now Playing.
- `lib/core/network/` — `ApiClient` (Dio + JWT refresh hook) and `NemoWsClient` (auto-reconnecting RPC WebSocket).
- `lib/features/shell/` — Navigation shell connecting Dashboard, Scenarios, Schedule, Memory MCP, and Settings tabs.
