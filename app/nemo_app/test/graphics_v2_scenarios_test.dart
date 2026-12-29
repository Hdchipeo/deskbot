import 'package:flutter/material.dart';
import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/features/scenarios/graphics_v2_catalog.dart';
import 'package:nemo_app/features/scenarios/scenarios_screen.dart';

void main() {
  test('GraphicsV2Controller enforces RBAC, approved-only, strict ACK & isolation', () {
    final ctrl = GraphicsV2Controller(initialDeviceId: 'deskbot-01');

    // Catalog counts match P5-F rc1
    expect(GraphicsV2CatalogData.propsTotal, 100);
    expect(GraphicsV2CatalogData.animationsActive, 40);
    expect(GraphicsV2CatalogData.foleyTotal, 80);
    expect(GraphicsV2CatalogData.reservedAnimationId, 's16_focus_timer');

    // User can enable/disable and configure ducking, but cannot draft/publish/rollback
    ctrl.toggleScenarioEnabled('s17_workout');
    expect(ctrl.state.enabledIds.contains('s17_workout'), isTrue);
    ctrl.setVoiceDuckDb(-18);
    expect(ctrl.state.voiceDuckDb, -18);
    expect(ctrl.createDraft(animIds: ['s01_morning_coffee'], isAdmin: false), isFalse);
    expect(ctrl.rollback(isAdmin: false), isFalse);

    // Approved-only guard blocks review_required
    expect(ctrl.createDraft(animIds: ['s13_plant_care'], isAdmin: true), isTrue);
    expect(ctrl.validateDraft(isAdmin: true), isFalse);
    expect(ctrl.state.approvedOnlyOk, isFalse);
    expect(ctrl.publishStaging(isAdmin: true), isFalse);

    // Approved scene flows draft -> validate -> publish -> bad ACK rejected -> exact ACK applied
    expect(ctrl.createDraft(animIds: ['s01_morning_coffee'], isAdmin: true), isTrue);
    expect(ctrl.validateDraft(isAdmin: true), isTrue);
    expect(ctrl.publishStaging(isAdmin: true), isTrue);
    final t = ctrl.state.activeTicket!;
    expect(t.applied, isFalse);

    expect(
      ctrl.recordDeviceAck(
        deviceId: 'wrong-device',
        fileId: t.fileId,
        dstPath: t.dstPath,
        revision: t.revision,
        sha256: t.sha256,
      ),
      isFalse,
    );
    expect(ctrl.state.stagingState, 'staging_published_awaiting_ack');

    expect(
      ctrl.recordDeviceAck(
        deviceId: t.deviceId,
        fileId: t.fileId,
        dstPath: t.dstPath,
        revision: t.revision,
        sha256: t.sha256,
      ),
      isTrue,
    );
    expect(ctrl.state.stagingState, 'applied');
    expect(ctrl.state.appliedRevision, t.revision);

    // Rollback resets applied and keeps V2 OFF
    expect(ctrl.rollback(isAdmin: true), isTrue);
    expect(ctrl.state.stagingState, 'rolled_back');
    expect(ctrl.state.defaultRuntimeV2, 'OFF');
    expect(ctrl.state.appliedRevision, isNull);

    // Device switch strictly isolates state
    ctrl.toggleScenarioEnabled('s03_coding');
    ctrl.bindDevice('deskbot-02');
    expect(ctrl.state.deviceId, 'deskbot-02');
    expect(ctrl.state.revision, 0);
    expect(ctrl.state.enabledIds.contains('s03_coding'), isFalse);
  });

  testWidgets('ScenariosScreen hides Graphics V2 in consumer mode and preserves admin override', (tester) async {
    await tester.pumpWidget(
      const ProviderScope(
        child: MaterialApp(home: Scaffold(body: ScenariosScreen())),
      ),
    );
    await tester.pumpAndSettle();

    // Consumer mode completely hides unreleased Graphics V2 tabs & technical metadata.
    expect(find.text('Graphics V2'), findsNothing);
    expect(find.text('Library50'), findsNothing);
    expect(find.textContaining('P5-F RC1'), findsNothing);
    expect(find.textContaining('PSRAM'), findsNothing);
    expect(find.textContaining('Foley'), findsNothing);
    expect(find.text('V2: OFF'), findsNothing);

    // Admin/dev preview override still accesses Graphics V2 cleanly.
    await tester.pumpWidget(
      const ProviderScope(
        child: MaterialApp(
          home: Scaffold(body: ScenariosScreen(allowGraphicsV2Override: true)),
        ),
      ),
    );
    await tester.pumpAndSettle();
    expect(find.text('Library50'), findsOneWidget);
    expect(find.text('Graphics V2'), findsOneWidget);

    await tester.tap(find.text('Graphics V2'));
    await tester.pumpAndSettle();

    expect(find.textContaining('100 props / 40 anims / 80 Foley'), findsOneWidget);
    expect(find.text('V2: OFF'), findsOneWidget);
    expect(find.text('Cà phê sáng'), findsOneWidget);
  });
}
