import 'package:flutter_riverpod/flutter_riverpod.dart';

/// Read-only Graphics V2 catalog entry (mirrors P5-F rc1 candidate bundle).
class GraphicsV2Item {
  const GraphicsV2Item({
    required this.id,
    required this.titleVi,
    required this.kind,
    required this.reviewStatus,
    required this.durationMs,
    required this.psramRing2Kib,
    this.propRefs = const [],
  });

  final String id;
  final String titleVi;
  final String kind;
  final String reviewStatus;
  final int durationMs;
  final double psramRing2Kib;
  final List<String> propRefs;

  bool get isApproved => reviewStatus == 'approved';
}

class GraphicsV2StagingTicket {
  const GraphicsV2StagingTicket({
    required this.fileId,
    required this.deviceId,
    required this.dstPath,
    required this.revision,
    required this.sha256,
    required this.animIds,
    this.applied = false,
  });

  final String fileId;
  final String deviceId;
  final String dstPath;
  final int revision;
  final String sha256;
  final List<String> animIds;
  final bool applied;

  GraphicsV2StagingTicket copyWith({bool? applied}) => GraphicsV2StagingTicket(
        fileId: fileId,
        deviceId: deviceId,
        dstPath: dstPath,
        revision: revision,
        sha256: sha256,
        animIds: animIds,
        applied: applied ?? this.applied,
      );
}

class GraphicsV2State {
  const GraphicsV2State({
    this.deviceId,
    this.enabledIds = const {'s01_morning_coffee'},
    this.voiceDuckDb = -12.0,
    this.filterStatus = 'all',
    this.searchQuery = '',
    this.stagingState = 'idle',
    this.revision = 0,
    this.defaultRuntimeV2 = 'OFF',
    this.draftAnimIds = const [],
    this.validated = false,
    this.approvedOnlyOk = false,
    this.activeTicket,
    this.appliedRevision,
    this.lastError,
  });

  final String? deviceId;
  final Set<String> enabledIds;
  final double voiceDuckDb;
  final String filterStatus;
  final String searchQuery;
  final String stagingState;
  final int revision;
  final String defaultRuntimeV2;
  final List<String> draftAnimIds;
  final bool validated;
  final bool approvedOnlyOk;
  final GraphicsV2StagingTicket? activeTicket;
  final int? appliedRevision;
  final String? lastError;

  GraphicsV2State copyWith({
    String? deviceId,
    Set<String>? enabledIds,
    double? voiceDuckDb,
    String? filterStatus,
    String? searchQuery,
    String? stagingState,
    int? revision,
    String? defaultRuntimeV2,
    List<String>? draftAnimIds,
    bool? validated,
    bool? approvedOnlyOk,
    GraphicsV2StagingTicket? activeTicket,
    bool clearTicket = false,
    int? appliedRevision,
    bool clearApplied = false,
    String? lastError,
    bool clearError = false,
  }) =>
      GraphicsV2State(
        deviceId: deviceId ?? this.deviceId,
        enabledIds: enabledIds ?? this.enabledIds,
        voiceDuckDb: voiceDuckDb ?? this.voiceDuckDb,
        filterStatus: filterStatus ?? this.filterStatus,
        searchQuery: searchQuery ?? this.searchQuery,
        stagingState: stagingState ?? this.stagingState,
        revision: revision ?? this.revision,
        defaultRuntimeV2: defaultRuntimeV2 ?? this.defaultRuntimeV2,
        draftAnimIds: draftAnimIds ?? this.draftAnimIds,
        validated: validated ?? this.validated,
        approvedOnlyOk: approvedOnlyOk ?? this.approvedOnlyOk,
        activeTicket: clearTicket ? null : (activeTicket ?? this.activeTicket),
        appliedRevision:
            clearApplied ? null : (appliedRevision ?? this.appliedRevision),
        lastError: clearError ? null : (lastError ?? this.lastError),
      );
}

/// Offline-capable summary of `nemo-graphics-v2-p5f-rc1` (100/40/80).
class GraphicsV2CatalogData {
  const GraphicsV2CatalogData._();

  static const String bundleId = 'nemo-graphics-v2-p5f-rc1';
  static const int propsTotal = 100;
  static const int propsApproved = 20;
  static const int propsReviewRequired = 80;
  static const int animationsActive = 40;
  static const int animationsApproved = 6;
  static const int animationsReviewRequired = 34;
  static const int foleyTotal = 80;
  static const String reservedAnimationId = 's16_focus_timer';
  static const double psramCeilingRing2Kib = 271.5;
  static const double psramReserveKib = 160.0;
  static const String hardwareFpsGate = 'FAIL_HELD_TO_P7';

  static const List<GraphicsV2Item> featuredItems = [
    GraphicsV2Item(
      id: 's01_morning_coffee',
      titleVi: 'Cà phê sáng',
      kind: 'scene',
      reviewStatus: 'approved',
      durationMs: 4500,
      psramRing2Kib: 148.2,
      propRefs: ['p001', 'p021'],
    ),
    GraphicsV2Item(
      id: 's02_drink_water',
      titleVi: 'Uống nước',
      kind: 'scene',
      reviewStatus: 'approved',
      durationMs: 3600,
      psramRing2Kib: 132.5,
      propRefs: ['p002'],
    ),
    GraphicsV2Item(
      id: 's03_coding',
      titleVi: 'Lập trình',
      kind: 'scene',
      reviewStatus: 'approved',
      durationMs: 5200,
      psramRing2Kib: 196.4,
      propRefs: ['p011'],
    ),
    GraphicsV2Item(
      id: 's06_sketch',
      titleVi: 'Phác thảo tranh',
      kind: 'scene',
      reviewStatus: 'approved',
      durationMs: 10000,
      psramRing2Kib: 268.0,
      propRefs: ['p014', 'p015'],
    ),
    GraphicsV2Item(
      id: 's08_bedtime',
      titleVi: 'Giờ đi ngủ',
      kind: 'scene',
      reviewStatus: 'approved',
      durationMs: 4800,
      psramRing2Kib: 0.0,
    ),
    GraphicsV2Item(
      id: 's17_workout',
      titleVi: 'Tập tạ',
      kind: 'scene',
      reviewStatus: 'approved',
      durationMs: 4200,
      psramRing2Kib: 184.7,
      propRefs: ['p012'],
    ),
    GraphicsV2Item(
      id: 's05_read_book',
      titleVi: 'Đọc sách',
      kind: 'scene',
      reviewStatus: 'review_required',
      durationMs: 5000,
      psramRing2Kib: 217.3,
      propRefs: ['p069'],
    ),
    GraphicsV2Item(
      id: 's11_puzzle',
      titleVi: 'Ghép hình',
      kind: 'scene',
      reviewStatus: 'review_required',
      durationMs: 4400,
      psramRing2Kib: 133.0,
    ),
    GraphicsV2Item(
      id: 's13_plant_care',
      titleVi: 'Tưới cây',
      kind: 'scene',
      reviewStatus: 'review_required',
      durationMs: 4600,
      psramRing2Kib: 211.9,
    ),
    GraphicsV2Item(
      id: 's15_cat_friend',
      titleVi: 'Chơi với mèo',
      kind: 'scene',
      reviewStatus: 'review_required',
      durationMs: 4500,
      psramRing2Kib: 174.1,
    ),
    GraphicsV2Item(
      id: 'm11_low_battery',
      titleVi: 'Pin yếu',
      kind: 'micro',
      reviewStatus: 'review_required',
      durationMs: 2600,
      psramRing2Kib: 92.4,
    ),
    GraphicsV2Item(
      id: 'e11_listening',
      titleVi: 'Lắng nghe (im lặng)',
      kind: 'eye',
      reviewStatus: 'review_required',
      durationMs: 2200,
      psramRing2Kib: 0.0,
    ),
  ];

  static GraphicsV2Item? findById(String id) {
    for (final item in featuredItems) {
      if (item.id == id) return item;
    }
    return null;
  }
}

/// Device-isolated controller enforcing RBAC, approved-only publish, and strict ACK.
class GraphicsV2Controller extends StateNotifier<GraphicsV2State> {
  GraphicsV2Controller({String? initialDeviceId})
      : super(GraphicsV2State(deviceId: initialDeviceId));

  void bindDevice(String? deviceId) {
    if (state.deviceId == deviceId) return;
    // Strict device isolation: reset staging & prefs whenever switching robots.
    state = GraphicsV2State(deviceId: deviceId);
  }

  void setFilter(String status) {
    state = state.copyWith(filterStatus: status, clearError: true);
  }

  void setSearch(String query) {
    state = state.copyWith(searchQuery: query, clearError: true);
  }

  void toggleScenarioEnabled(String animId) {
    final next = Set<String>.from(state.enabledIds);
    if (!next.add(animId)) {
      next.remove(animId);
    }
    state = state.copyWith(enabledIds: next, clearError: true);
  }

  void setVoiceDuckDb(double value) {
    final clamped = value.clamp(-30.0, 0.0);
    state = state.copyWith(voiceDuckDb: clamped, clearError: true);
  }

  bool createDraft({required List<String> animIds, required bool isAdmin}) {
    if (!isAdmin) {
      state = state.copyWith(lastError: 'Chỉ Admin mới được tạo draft phát hành.');
      return false;
    }
    if (animIds.isEmpty) {
      state = state.copyWith(lastError: 'Chọn ít nhất một kịch bản.');
      return false;
    }
    state = state.copyWith(
      revision: state.revision + 1,
      stagingState: 'draft',
      draftAnimIds: List<String>.from(animIds)..sort(),
      validated: false,
      approvedOnlyOk: false,
      clearError: true,
    );
    return true;
  }

  bool validateDraft({required bool isAdmin}) {
    if (!isAdmin) {
      state = state.copyWith(lastError: 'Chỉ Admin mới được kiểm tra phát hành.');
      return false;
    }
    if (state.draftAnimIds.isEmpty) {
      state = state.copyWith(lastError: 'Chưa có draft để kiểm tra.');
      return false;
    }
    final unapproved = state.draftAnimIds.where((id) {
      final item = GraphicsV2CatalogData.findById(id);
      return item == null || !item.isApproved;
    }).toList();
    final psramOver = state.draftAnimIds.any((id) {
      final item = GraphicsV2CatalogData.findById(id);
      return item != null &&
          item.psramRing2Kib > GraphicsV2CatalogData.psramCeilingRing2Kib;
    });
    final ok = unapproved.isEmpty && !psramOver;
    state = state.copyWith(
      validated: true,
      approvedOnlyOk: unapproved.isEmpty,
      stagingState: ok ? 'validated' : 'draft',
      lastError: unapproved.isNotEmpty
          ? 'Chặn asset chưa duyệt (review_required): ${unapproved.join(", ")}'
          : (psramOver ? 'Vượt trần PSRAM ring2 271.5 KiB.' : null),
      clearError: ok,
    );
    return ok;
  }

  bool publishStaging({required bool isAdmin}) {
    if (!isAdmin) {
      state = state.copyWith(lastError: 'Chỉ Admin mới được publish staging.');
      return false;
    }
    if (!state.validated || !state.approvedOnlyOk) {
      state = state.copyWith(
          lastError: 'Cần validate đạt chuẩn approved-only trước khi publish.');
      return false;
    }
    final dev = state.deviceId;
    if (dev == null || dev.isEmpty) {
      state = state.copyWith(lastError: 'Chưa chọn robot đích.');
      return false;
    }
    final rev = state.revision;
    state = state.copyWith(
      stagingState: 'staging_published_awaiting_ack',
      activeTicket: GraphicsV2StagingTicket(
        fileId: 'gv2-staging-r$rev',
        deviceId: dev,
        dstPath: '/sdcard/staging/graphics_v2_rev$rev',
        revision: rev,
        sha256: 'sha256-r$rev-${state.draftAnimIds.join("_")}',
        animIds: state.draftAnimIds,
      ),
      clearError: true,
    );
    return true;
  }

  bool recordDeviceAck({
    required String deviceId,
    required String fileId,
    required String dstPath,
    required int revision,
    required String sha256,
  }) {
    final t = state.activeTicket;
    if (t == null || state.stagingState != 'staging_published_awaiting_ack') {
      state = state.copyWith(lastError: 'Không có gói staging nào đang chờ ACK.');
      return false;
    }
    final ok = deviceId == t.deviceId &&
        fileId == t.fileId &&
        dstPath == t.dstPath &&
        revision == t.revision &&
        sha256 == t.sha256;
    if (!ok) {
      state = state.copyWith(
          lastError: 'ACK không khớp ticket — giữ nguyên chờ ACK.');
      return false;
    }
    state = state.copyWith(
      stagingState: 'applied',
      activeTicket: t.copyWith(applied: true),
      appliedRevision: t.revision,
      clearError: true,
    );
    return true;
  }

  void cancel() {
    state = state.copyWith(
      stagingState: 'cancelled',
      activeTicket: state.activeTicket?.copyWith(applied: false),
      clearError: true,
    );
  }

  bool rollback({required bool isAdmin}) {
    if (!isAdmin) {
      state = state.copyWith(lastError: 'Chỉ Admin mới được rollback.');
      return false;
    }
    state = state.copyWith(
      revision: state.revision + 1,
      stagingState: 'rolled_back',
      defaultRuntimeV2: 'OFF',
      clearTicket: true,
      clearApplied: true,
      clearError: true,
    );
    return true;
  }
}

final graphicsV2ControllerProvider =
    StateNotifierProvider<GraphicsV2Controller, GraphicsV2State>(
  (ref) => GraphicsV2Controller(),
);
