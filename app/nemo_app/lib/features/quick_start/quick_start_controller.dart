import 'dart:async';
import 'dart:math';

import 'package:dio/dio.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';

import '../../core/network/api_client.dart';
import '../../core/network/ws_client.dart';
import '../../core/providers/app_providers.dart';
import '../pairing/device_controller.dart';

typedef QuickStartScope = ({
  String userId,
  String deviceId,
  int ownershipVersion
});

enum QuickStartStep { paired, wifi, conversation, voice, explored }

enum TrialStatus {
  idle,
  starting,
  listening,
  confirmed,
  timedOut,
  offline,
  unavailable
}

class QuickStartProgress {
  QuickStartProgress.fromJson(Map<String, dynamic> json)
      : hidden = json['hidden'] == true,
        deskbot = json['profile'] == 'deskbot',
        completed = {
          for (final step in QuickStartStep.values)
            if (json['steps'] is Map && json['steps'][step.name] == true) step,
        };

  final bool hidden;
  final bool deskbot;
  final Set<QuickStartStep> completed;
}

typedef QuickStartState = ({
  QuickStartProgress? progress,
  bool error,
  bool unavailable,
  bool saving,
  bool online,
  TrialStatus trial,
});

final quickStartProvider = StateNotifierProvider.autoDispose
    .family<QuickStartController, QuickStartState, QuickStartScope>(
        (ref, scope) {
  final ws = ref.watch(wsClientProvider);
  final controller = QuickStartController(
    scope: scope,
    api: ref.watch(apiClientProvider),
    device: ref.watch(deviceControllerProvider.notifier),
    events: ws.events,
  );
  ref.listen(
    deviceControllerProvider.select(
        (value) => value.ready && value.activeDeviceId == scope.deviceId),
    (_, online) => controller.setOnline(online),
    fireImmediately: true,
  );
  ref.listen(
    deviceControllerProvider.select((value) =>
        value.activeDeviceId == scope.deviceId &&
        value.wsState == WsConnectionState.connected),
    (_, connected) {
      if (connected) unawaited(controller.refresh());
    },
  );
  unawaited(controller.refresh());
  return controller;
});

class QuickStartController extends StateNotifier<QuickStartState> {
  QuickStartController({
    required this.scope,
    required NemoApiClient api,
    required DeviceController device,
    required Stream<Map<String, dynamic>> events,
  })  : _api = api,
        _device = device,
        super((
          progress: null,
          error: false,
         unavailable: false,
          saving: false,
          online: false,
          trial: TrialStatus.idle
        )) {
    _events = events.listen(_onEvent);
  }

  final QuickStartScope scope;
  final NemoApiClient _api;
  final DeviceController _device;
  late final StreamSubscription<Map<String, dynamic>> _events;
  final _nonce = Random.secure().nextInt(1 << 30).toRadixString(36);
  final _requests = CancelToken();
  int _request = 0;
  int _sequence = 0;
  String? _trialId;
  Timer? _deadline;
  bool _checkingProfile = false;

  String get _path =>
      '/api/v1/devices/${Uri.encodeComponent(scope.deviceId)}/quick-start';

  QuickStartProgress _decode(Map<String, dynamic>? body) {
    if (body == null ||
        body['device_id'] != scope.deviceId ||
        body['ownership_version'] != scope.ownershipVersion ||
        body['steps'] is! Map) {
      throw StateError('Quick Start scope changed');
    }
    return QuickStartProgress.fromJson(body);
  }

  void _update({
    QuickStartProgress? progress,
    bool? error,
    bool? unavailable,
    bool? saving,
    bool? online,
    TrialStatus? trial,
    bool clear = false,
  }) {
    state = (
      progress: clear ? null : progress ?? state.progress,
      error: error ?? state.error,
      unavailable: unavailable ?? state.unavailable,
      saving: saving ?? state.saving,
      online: online ?? state.online,
      trial: trial ?? state.trial,
    );
  }

  Future<void> refresh() async {
    if (!mounted || state.saving) return;
    final request = ++_request;
    try {
      final response = await _api.raw
          .get<Map<String, dynamic>>(_path, cancelToken: _requests);
      if (mounted && request == _request) {
        final progress = _decode(response.data);
        if (progress.hidden) cancelTrial();
        _update(progress: progress, error: false, unavailable: false);
      }
    } catch (error) {
      if (mounted && request == _request) _readError(error);
    }
  }

  void _readError(Object error) {
    final denied = error is DioException &&
        [401, 403, 404].contains(error.response?.statusCode);
    final revoked = denied || error is StateError;
    if (revoked) cancelTrial();
    _update(
      error: true,
      clear: revoked,
      unavailable: revoked || state.unavailable,
    );
  }

  Future<void> setHidden(bool hidden) async {
    if (state.saving || state.progress == null) return;
    if (hidden) cancelTrial();
    ++_request;
    _update(saving: true, error: false);
    try {
      final response = await _api.raw.patch<Map<String, dynamic>>(
        _path,
        data: {'hidden': hidden, 'ownership_version': scope.ownershipVersion},
        cancelToken: _requests,
      );
      if (!mounted) return;
      _update(progress: _decode(response.data), saving: false);
      // Catch changes made by another client while this write was in flight.
      unawaited(refresh());
    } catch (error) {
      if (!mounted) return;
      _update(saving: false);
      _readError(error);
    }
  }

  void setOnline(bool online) {
    if (state.online == online) return;
    _update(online: online);
    if (!online && _trialId != null) _finish(TrialStatus.offline);
    if (online) unawaited(refresh());
  }

  Future<void> startTrial() async {
    if (!state.online || state.progress?.deskbot != true || _trialId != null)
      return;
    final trialId = '$_nonce${(++_sequence).toRadixString(36)}';
    _trialId = trialId;
    _update(trial: TrialStatus.starting);
    try {
      final reply = await _trialRpc(trialId, 'start');
      if (!mounted || trialId != _trialId) return;
      final data = reply['data'];
      final timeout = data is Map ? data['timeout_ms'] : null;
      if (reply['ok'] != true ||
          timeout is! int ||
          timeout <= 0 ||
          timeout > 30000) {
        _finish(state.online ? TrialStatus.unavailable : TrialStatus.offline);
        return;
      }
      _update(trial: TrialStatus.listening);
      _deadline = Timer(
          Duration(milliseconds: timeout), () => _finish(TrialStatus.timedOut));
    } catch (_) {
      if (mounted && trialId == _trialId) {
        _finish(state.online ? TrialStatus.unavailable : TrialStatus.offline);
      }
    }
  }

  Future<Map<String, dynamic>> _trialRpc(String id, String action) async {
    if (_device.selectedId != scope.deviceId ||
        _device.userId != scope.userId) {
      throw StateError('Quick Start scope changed');
    }
    return _device.sendRpc(
      'quick_start_trial',
      params: {
        'action': action,
        'trial_id': id,
        'ownership_version': scope.ownershipVersion,
      },
      timeout: const Duration(seconds: 4),
    );
  }

  void cancelTrial() {
    final id = _trialId;
    _finish(TrialStatus.idle);
    if (id != null && state.online) unawaited(_cancelRemotely(id));
  }

  Future<void> _cancelRemotely(String id) async {
    try {
      await _trialRpc(id, 'cancel');
    } catch (_) {
      // A lost connection invalidates the socket-bound trial.
    }
  }

  void _finish(TrialStatus result) {
    _trialId = null;
    _deadline?.cancel();
    _deadline = null;
    _update(trial: result);
  }

  void _onEvent(Map<String, dynamic> event) {
    if (event['device_id'] != scope.deviceId) return;
    final type = event['type'];
    if (type == 'telemetry' &&
        state.online &&
        state.progress?.deskbot != true &&
        !_checkingProfile &&
        event['rig_registry_version'] is int) {
      _checkingProfile = true;
      unawaited(refresh().whenComplete(() => _checkingProfile = false));
      return;
    }
    if (event['ownership_version'] != scope.ownershipVersion) return;
    if (type == 'quick_start_changed') {
      unawaited(refresh());
    } else if (type == 'quick_start_confirmed' &&
        state.online &&
        _trialId != null &&
        event['trial_id'] == _trialId) {
      _finish(TrialStatus.confirmed);
      unawaited(refresh());
    }
  }

  @override
  void dispose() {
    _deadline?.cancel();
    _requests.cancel();
    unawaited(_events.cancel());
    super.dispose();
  }
}
