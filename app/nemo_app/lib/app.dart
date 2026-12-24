import 'package:flutter/foundation.dart';
import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:go_router/go_router.dart';

import 'core/providers/app_providers.dart';
import 'core/theme/nemo_theme.dart';
import 'features/auth/auth_controller.dart';
import 'features/auth/login_screen.dart';
import 'features/auth/register_screen.dart';
import 'features/pairing/pairing_screen.dart';
import 'features/phone_bridge/phone_bridge_screen.dart';
import 'features/shell/nemo_shell_screen.dart';
import 'features/ota/firmware_update_screen.dart';
import 'features/pairing/manage_devices_screen.dart';

final routerProvider = Provider<GoRouter>((ref) {
  final auth = ref.watch(authControllerProvider.select((a) => a.status));

  return GoRouter(
    initialLocation: '/',
    redirect: (context, state) {
      if (auth == AuthStatus.unknown) {
        return null;
      }
      final loggedIn = auth == AuthStatus.authenticated;
      final onAuthRoute = state.matchedLocation == '/login' ||
          state.matchedLocation == '/register';

      if (!loggedIn && !onAuthRoute) return '/login';
      if (loggedIn && onAuthRoute) return '/';
      return null;
    },
    routes: [
      GoRoute(path: '/', builder: (_, __) => const NemoShellScreen()),
      GoRoute(path: '/login', builder: (_, __) => const LoginScreen()),
      GoRoute(path: '/register', builder: (_, __) => const RegisterScreen()),
      GoRoute(path: '/pair', builder: (_, __) => const PairingScreen()),
      GoRoute(
          path: '/devices', builder: (_, __) => const ManageDevicesScreen()),
      GoRoute(path: '/bridge', builder: (_, __) => const PhoneBridgeScreen()),
      GoRoute(
          path: '/ota/:deviceId',
          builder: (_, state) => FirmwareUpdateScreen(
              deviceId: state.pathParameters['deviceId']!)),
    ],
  );
});

class NemoApp extends ConsumerStatefulWidget {
  const NemoApp({super.key});

  @override
  ConsumerState<NemoApp> createState() => _NemoAppState();
}

class _NemoAppState extends ConsumerState<NemoApp> with WidgetsBindingObserver {
  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    super.dispose();
  }

  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    if (state == AppLifecycleState.resumed) {
      ref.read(authControllerProvider.notifier).restoreSession();
      ref.read(wsClientProvider).onAppResumed();
    }
  }

  @override
  Widget build(BuildContext context) {
    final auth = ref.watch(authControllerProvider);
    if (auth.status == AuthStatus.unknown) {
      return MaterialApp(
          theme: NemoTheme.studio(),
          home: Scaffold(
              body: Center(
            child: auth.error == null
                ? const CircularProgressIndicator()
                : Column(mainAxisSize: MainAxisSize.min, children: [
                    Padding(
                        padding: const EdgeInsets.all(24),
                        child: Text(auth.error!, textAlign: TextAlign.center)),
                    FilledButton(
                        onPressed: () => ref
                            .read(authControllerProvider.notifier)
                            .restoreSession(),
                        child: const Text('Thử lại')),
                  ]),
          )));
    }
    final router = ref.watch(routerProvider);
    return MaterialApp.router(
      title: 'Nemo',
      debugShowCheckedModeBanner: false,
      theme: NemoTheme.studio(),
      routerConfig: router,
      builder: (context, child) {
        if (!kIsWeb || child == null) {
          return child ?? const SizedBox.shrink();
        }
        return _WebResponsiveShell(child: child);
      },
    );
  }
}

class _WebResponsiveShell extends StatelessWidget {
  const _WebResponsiveShell({required this.child});

  final Widget child;

  @override
  Widget build(BuildContext context) {
    return LayoutBuilder(
      builder: (context, constraints) {
        // Mobile browsers / installed PWA run edge-to-edge without any frame.
        if (constraints.maxWidth <= 600) {
          return child;
        }
        // Desktop browsers show a clean Studio soft-canvas card without fake bezels.
        final cardHeight = (constraints.maxHeight - 24).clamp(520.0, 960.0);
        return Container(
          color: NemoTheme.surfaceSoft,
          alignment: Alignment.center,
          padding: const EdgeInsets.symmetric(vertical: 12, horizontal: 16),
          child: ConstrainedBox(
            constraints: const BoxConstraints(maxWidth: 480),
            child: SizedBox(
              width: double.infinity,
              height: cardHeight,
              child: DecoratedBox(
                decoration: BoxDecoration(
                  color: NemoTheme.canvas,
                  borderRadius: BorderRadius.circular(28),
                  border: Border.all(color: NemoTheme.border),
                  boxShadow: const [
                    BoxShadow(
                      color: Color(0x14000000),
                      blurRadius: 32,
                      offset: Offset(0, 10),
                    ),
                  ],
                ),
                child: ClipRRect(
                  borderRadius: BorderRadius.circular(27),
                  child: child,
                ),
              ),
            ),
          ),
        );
      },
    );
  }
}
