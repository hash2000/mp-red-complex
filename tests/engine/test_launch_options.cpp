#include "test_command.h"
#include "Libs/Engine/launch/launch_options.h"

void TestEngine::testLaunchOptions_LongAndShortParameters() {
	const auto longOptions = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"),
		QStringLiteral("--theme"), QStringLiteral("Dark"),
		QStringLiteral("--application"), QStringLiteral("base"),
	});
	QVERIFY2(longOptions.isValid(), qPrintable(longOptions.error()));
	QCOMPARE(longOptions.theme(), QStringLiteral("dark"));
	QCOMPARE(longOptions.application(), QStringLiteral("base"));
	QCOMPARE(longOptions.systemAction(), LaunchOptions::SystemAction::None);
	QVERIFY(!longOptions.helpRequested());

	const auto shortOptions = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"),
		QStringLiteral("-t"), QStringLiteral("dark"),
		QStringLiteral("-a"), QStringLiteral("singletone"),
	});
	QVERIFY2(shortOptions.isValid(), qPrintable(shortOptions.error()));
	QCOMPARE(shortOptions.theme(), QStringLiteral("dark"));
	QCOMPARE(shortOptions.application(), QStringLiteral("singletone"));
}

void TestEngine::testLaunchOptions_EqualsAndLegacyForms() {
	const auto equalsOptions = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"),
		QStringLiteral("--theme=dark"),
		QStringLiteral("--application=base"),
	});
	QVERIFY2(equalsOptions.isValid(), qPrintable(equalsOptions.error()));
	QCOMPARE(equalsOptions.theme(), QStringLiteral("dark"));
	QCOMPARE(equalsOptions.application(), QStringLiteral("base"));

	// Прежний аргумент RedComplex.cmd означает check reset.
	const auto legacyOptions = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"),
		QStringLiteral("/update-config"),
	});
	QVERIFY2(legacyOptions.isValid(), qPrintable(legacyOptions.error()));
	QCOMPARE(legacyOptions.systemAction(), LaunchOptions::SystemAction::CheckReset);
}

void TestEngine::testLaunchOptions_ResetActions() {
	const auto hardLong = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"), QStringLiteral("--system-hard-reset") });
	QVERIFY(hardLong.isValid());
	QCOMPARE(hardLong.systemAction(), LaunchOptions::SystemAction::HardReset);

	const auto hardShort = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"), QStringLiteral("-H") });
	QVERIFY(hardShort.isValid());
	QCOMPARE(hardShort.systemAction(), LaunchOptions::SystemAction::HardReset);

	const auto hardSimplified = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"), QStringLiteral("--hard-reset") });
	QVERIFY(hardSimplified.isValid());
	QCOMPARE(hardSimplified.systemAction(), LaunchOptions::SystemAction::HardReset);

	const auto checkLong = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"), QStringLiteral("--system-check-reset") });
	QVERIFY(checkLong.isValid());
	QCOMPARE(checkLong.systemAction(), LaunchOptions::SystemAction::CheckReset);

	const auto checkShort = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"), QStringLiteral("-C") });
	QVERIFY(checkShort.isValid());
	QCOMPARE(checkShort.systemAction(), LaunchOptions::SystemAction::CheckReset);

	const auto checkSimplified = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"), QStringLiteral("--check-reset") });
	QVERIFY(checkSimplified.isValid());
	QCOMPARE(checkSimplified.systemAction(), LaunchOptions::SystemAction::CheckReset);

	const auto both = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"),
		QStringLiteral("--system-hard-reset"),
		QStringLiteral("--system-check-reset"),
	});
	QVERIFY(!both.isValid());
	QVERIFY(!both.error().isEmpty());
}

void TestEngine::testLaunchOptions_HelpAndInvalidArguments() {
	const auto help = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"), QStringLiteral("--help") });
	QVERIFY(help.isValid());
	QVERIFY(help.helpRequested());
	QVERIFY(help.helpText().contains(QStringLiteral("--theme")));
	QVERIFY(help.helpText().contains(QStringLiteral("--command")));
	QVERIFY(help.helpText().contains(QStringLiteral("--system-hard-reset")));
	QVERIFY(help.helpText().contains(QStringLiteral("--system-check-reset")));

	const auto unknown = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"), QStringLiteral("--unknown") });
	QVERIFY(!unknown.isValid());
	QVERIFY(!unknown.error().isEmpty());

	const auto positional = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"), QStringLiteral("extra") });
	QVERIFY(!positional.isValid());
	QVERIFY(!positional.error().isEmpty());

	const auto missingValue = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"), QStringLiteral("--theme") });
	QVERIFY(!missingValue.isValid());
	QVERIFY(!missingValue.error().isEmpty());
}

void TestEngine::testLaunchOptions_RejectsPathNames() {
	const auto theme = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"),
		QStringLiteral("--theme"), QStringLiteral("../dark"),
	});
	QVERIFY(!theme.isValid());

	const auto application = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"),
		QStringLiteral("--application"), QStringLiteral("base/../other"),
	});
	QVERIFY(!application.isValid());

	const auto empty = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"),
		QStringLiteral("--theme"), QString(),
	});
	QVERIFY(!empty.isValid());
}

void TestEngine::testLaunchOptions_CommandOption() {
	// Команда для CI и автоматизации: выполняется после построения оболочки.
	const auto longForm = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"),
		QStringLiteral("--command"), QStringLiteral("diag action=crash-test"),
	});
	QVERIFY2(longForm.isValid(), qPrintable(longForm.error()));
	QCOMPARE(longForm.command(), QStringLiteral("diag action=crash-test"));

	const auto equalsForm = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"),
		QStringLiteral("--command=diag action=bundle, path=C:/tmp/diag.zip"),
	});
	QVERIFY2(equalsForm.isValid(), qPrintable(equalsForm.error()));
	QCOMPARE(equalsForm.command(), QStringLiteral("diag action=bundle, path=C:/tmp/diag.zip"));

	const auto shortForm = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"),
		QStringLiteral("-c"), QStringLiteral("diag action=logs"),
	});
	QVERIFY2(shortForm.isValid(), qPrintable(shortForm.error()));
	QCOMPARE(shortForm.command(), QStringLiteral("diag action=logs"));

	const auto emptyCommand = LaunchOptions::parse({
		QStringLiteral("RedComplexLauncher.exe"),
		QStringLiteral("--command"), QStringLiteral("   "),
	});
	QVERIFY(!emptyCommand.isValid());
	QVERIFY(!emptyCommand.error().isEmpty());

	const auto withoutCommand = LaunchOptions::parse({ QStringLiteral("RedComplexLauncher.exe") });
	QVERIFY(withoutCommand.isValid());
	QVERIFY(withoutCommand.command().isEmpty());
}
