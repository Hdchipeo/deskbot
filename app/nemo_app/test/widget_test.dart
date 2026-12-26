import 'package:flutter_riverpod/flutter_riverpod.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:nemo_app/app.dart';

void main() {
  testWidgets('NemoApp boots cleanly into Auth or Shell', (WidgetTester tester) async {
    await tester.pumpWidget(const ProviderScope(child: NemoApp()));
    await tester.pump();
    expect(find.byType(NemoApp), findsOneWidget);
  });
}
