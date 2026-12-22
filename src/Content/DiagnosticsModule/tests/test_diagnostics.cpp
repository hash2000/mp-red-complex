#include "Content/DiagnosticsModule/commands/diag_command.h"
#include "Content/DiagnosticsModule/services/diagnostics_service.h"
#include "Content/DiagnosticsModule/widgets/diagnostics_info_dialog.h"
#include "Content/DiagnosticsModule/widgets/diagnostics_widget.h"
#include "Libs/Diag/crash/crash_reporter.h"
#include "Libs/Diag/log/log_service.h"
#include "Libs/DocumentsUI/themes/document_tab_theme.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/command_controller.h"
#include "Libs/Engine/scripting/command_processor.h"
#include "Libs/Engine/services/services_registry.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLineEdit>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QToolButton>
#include <QtTest/QtTest>

#include <memory>

namespace {

/// Реестр сервисов с открытой регистрацией готового экземпляра.
class TestServicesRegistry : public ServicesRegistry {
public:
	template<typename T>
	void addService(std::unique_ptr<T> service) {
		registerService<T>(std::move(service));
	}
};

/// Контроллер для команд: процессор с одной командой `diag` и реестр,
/// в котором лежит служба диагностики.
class DiagnosticsTestController : public CommandController {
public:
	explicit DiagnosticsTestController(std::unique_ptr<DiagnosticsService> diagnostics)
		: CommandController(nullptr, nullptr)
		, registry(std::make_unique<TestServicesRegistry>()) {
		registry->addService<DiagnosticsService>(std::move(diagnostics));

		processor = std::make_unique<CommandProcessor>(nullptr);
		processor->registerCommand(std::make_unique<DiagCommand>());
	}

	~DiagnosticsTestController() override = default;

	CommandProcessor* commandProcessor() const override {
		return processor.get();
	}

	ServicesRegistry* services() const override {
		return registry.get();
	}

	bool run(const QString& text,
		const std::shared_ptr<CommandContext>& context,
		QSignalSpy& output) {
		output.clear();
		const bool result = processor->execute(text, context);
		QCoreApplication::processEvents();
		return result;
	}

	QString collected(const QSignalSpy& output) const {
		QString text;
		for (int index = 0; index < output.count(); index++) {
			text += output.at(index).at(0).toString();
			text += QLatin1Char('\n');
		}
		return text;
	}

private:
	void initContext() override {
	}

	std::unique_ptr<CommandProcessor> processor;
	std::unique_ptr<TestServicesRegistry> registry;
};

} // namespace

class TestDiagnostics : public QObject {
	Q_OBJECT

private slots:
	void testStatus_ReportsLogAndCrashState();
	void testStatus_WithoutServicesIsEmpty();
	void testBuildBundle_WritesArchiveWithManifest();
	void testCommand_StatusPrintsState();
	void testCommand_BundleWritesArchive();
	void testCommand_SendWithoutUploaderWarns();
	void testCommand_UnknownActionFails();
	void testTheme_HasColorAndGlyphForDocument();
	void testInfoDialog_ValuesAreReadOnlyAndCopyable();
	void testWidget_ButtonsAreGlyphOnly();
};

void TestDiagnostics::testStatus_ReportsLogAndCrashState() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	LogService logService;
	LogServiceOptions logOptions;
	logOptions.minimumLevel = LogLevel::Debug;
	QVERIFY2(logService.start(logOptions), qPrintable(logService.lastError()));

	LogFileOptions fileOptions;
	fileOptions.directory = directory.filePath(QStringLiteral("logs"));
	QVERIFY2(logService.enableFileLogging(fileOptions), qPrintable(logService.lastError()));

	CrashReporter reporter;
	CrashReporterOptions crashOptions;
	crashOptions.directory = directory.filePath(QStringLiteral("crashes"));
	crashOptions.applicationName = QStringLiteral("test-app");
	crashOptions.hangTimeoutSeconds = 0;
	QVERIFY(reporter.install(crashOptions));

	const auto report = reporter.captureDump(QStringLiteral("manual"),
		QStringLiteral("test dump"));
	QVERIFY(report.has_value());

	qInfo().noquote() << QLatin1String("diagnostics marker");

	DiagnosticsService service(nullptr);
	const auto status = service.status();

	QCOMPARE(status.logDirectory, QDir(fileOptions.directory).absolutePath());
	QVERIFY(status.logRecords > 0);
	QVERIFY(status.logCapacity > 0);
	QCOMPARE(status.crashDirectory, QDir(crashOptions.directory).absolutePath());
	QCOMPARE(status.crashReports, 1);
	QCOMPARE(status.lastCrashKind, QStringLiteral("manual"));
	QVERIFY(status.lastCrashDump.endsWith(QStringLiteral(".dmp")));
	QVERIFY(!status.uploaderActive);

	QVERIFY(service.recentLogLines(10).join(QLatin1Char('\n'))
		.contains(QStringLiteral("diagnostics marker")));

	reporter.uninstall();
	logService.stop();
}

void TestDiagnostics::testStatus_WithoutServicesIsEmpty() {
	QVERIFY(LogService::active() == nullptr);
	QVERIFY(CrashReporter::active() == nullptr);

	DiagnosticsService service(nullptr);
	const auto status = service.status();

	QVERIFY(status.logDirectory.isEmpty());
	QVERIFY(status.crashDirectory.isEmpty());
	QCOMPARE(status.crashReports, 0);
	QVERIFY(service.recentLogLines(10).isEmpty());

	QString error;
	QVERIFY(!service.buildBundle(QDir::tempPath() + QStringLiteral("/diag-empty.zip"), &error));
	QVERIFY(!error.isEmpty());

	QVERIFY(!service.uploadPending());
}

void TestDiagnostics::testBuildBundle_WritesArchiveWithManifest() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	LogService logService;
	LogServiceOptions logOptions;
	logOptions.minimumLevel = LogLevel::Debug;
	QVERIFY2(logService.start(logOptions), qPrintable(logService.lastError()));

	qInfo().noquote() << QLatin1String("bundle marker");
	logService.addBreadcrumb(QStringLiteral("ui"), QStringLiteral("document opened"));

	DiagnosticsService service(nullptr);

	const auto archivePath = directory.filePath(QStringLiteral("diag.zip"));
	QString error;
	QVERIFY2(service.buildBundle(archivePath, &error), qPrintable(error));
	QVERIFY(QFileInfo::exists(archivePath));

	QFile archive(archivePath);
	QVERIFY(archive.open(QIODevice::ReadOnly));
	const auto bytes = archive.readAll();

	QVERIFY(bytes.startsWith("PK"));
	QVERIFY(bytes.contains("manifest.json"));
	QVERIFY(bytes.contains("logs/records.jsonl"));
	QVERIFY(bytes.contains("breadcrumbs.json"));

	logService.stop();
}

void TestDiagnostics::testCommand_StatusPrintsState() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	LogService logService;
	QVERIFY2(logService.start(), qPrintable(logService.lastError()));

	DiagnosticsTestController controller(std::make_unique<DiagnosticsService>(nullptr));
	QSignalSpy output(&controller, &CommandController::outputRequested);

	QVERIFY(controller.run(QStringLiteral("diag action=status"),
		controller.globalContext(), output));

	const auto text = controller.collected(output);
	QVERIFY(text.contains(QStringLiteral("Приложение")));
	QVERIFY(text.contains(QStringLiteral("Отчётов о падениях")));

	logService.stop();
}

void TestDiagnostics::testCommand_BundleWritesArchive() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	LogService logService;
	QVERIFY2(logService.start(), qPrintable(logService.lastError()));

	DiagnosticsTestController controller(std::make_unique<DiagnosticsService>(nullptr));
	QSignalSpy output(&controller, &CommandController::outputRequested);

	const auto archivePath = directory.filePath(QStringLiteral("command.zip"));
	QVERIFY(controller.run(
		QStringLiteral("diag action=bundle, path=") + archivePath,
		controller.globalContext(), output));

	QVERIFY(QFileInfo::exists(archivePath));
	QVERIFY(controller.collected(output).contains(QStringLiteral("Диагностический архив")));

	logService.stop();
}

void TestDiagnostics::testCommand_SendWithoutUploaderWarns() {
	DiagnosticsTestController controller(std::make_unique<DiagnosticsService>(nullptr));
	QSignalSpy output(&controller, &CommandController::outputRequested);

	QVERIFY(!controller.run(QStringLiteral("diag action=send"),
		controller.globalContext(), output));

	QVERIFY(controller.collected(output)
		.contains(QStringLiteral("приёмник не настроен")));
}

void TestDiagnostics::testCommand_UnknownActionFails() {
	DiagnosticsTestController controller(std::make_unique<DiagnosticsService>(nullptr));
	QSignalSpy output(&controller, &CommandController::outputRequested);

	QVERIFY(!controller.run(QStringLiteral("diag action=unknown"),
		controller.globalContext(), output));

	QVERIFY(controller.collected(output)
		.contains(QStringLiteral("неизвестное действие")));
}

void TestDiagnostics::testTheme_HasColorAndGlyphForDocument() {
	// Новый класс документа обязан быть оформлен в теме: цвет и глиф вкладки
	// задаются и по классу, и по xtype (см. docs/development/style.md, «Виджеты и документы модулей»).
	const auto themeDirectory = QStringLiteral(REDCOMPLEX_CONFIGURATIONS_DIR)
		+ QStringLiteral("/assets/themes/dark");

	const auto theme = DocumentTabTheme::loadFromThemeDirectory(themeDirectory);
	QVERIFY(!theme.isEmpty());

	const auto className = QStringLiteral("Content.Diagnostics.Diagnostics");
	const auto xtype = QStringLiteral("diagnostics");

	QVERIFY2(theme.colorFor(className, {}).isValid(), "нет цвета по классу документа");
	QVERIFY2(theme.colorFor({}, xtype).isValid(), "нет цвета по xtype");
	QVERIFY2(!theme.glyphFor(className, {}).isEmpty(), "нет глифа по классу документа");
	QVERIFY2(!theme.glyphFor({}, xtype).isEmpty(), "нет глифа по xtype");
}

void TestDiagnostics::testInfoDialog_ValuesAreReadOnlyAndCopyable() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	LogService logService;
	QVERIFY2(logService.start(), qPrintable(logService.lastError()));

	LogFileOptions fileOptions;
	fileOptions.directory = directory.filePath(QStringLiteral("logs"));
	QVERIFY2(logService.enableFileLogging(fileOptions), qPrintable(logService.lastError()));

	CrashReporter reporter;
	CrashReporterOptions crashOptions;
	crashOptions.directory = directory.filePath(QStringLiteral("crashes"));
	crashOptions.hangTimeoutSeconds = 0;
	QVERIFY(reporter.install(crashOptions));

	DiagnosticsService service(nullptr);
	DiagnosticsInfoDialog dialog(&service);
	dialog.refresh();

	// Все значения — только для чтения: текст выделяется и копируется.
	const auto fields = dialog.findChildren<QLineEdit*>();
	QVERIFY(!fields.isEmpty());
	for (auto* field : fields) {
		QVERIFY2(field->isReadOnly(), qPrintable(field->objectName()));
	}

	QStringList values;
	for (auto* field : fields) {
		values.append(field->text());
	}
	QVERIFY(values.contains(QDir(fileOptions.directory).absolutePath()));
	QVERIFY(values.contains(QDir(crashOptions.directory).absolutePath()));

	// Кнопки открытия каталогов стоят рядом с соответствующими надписями.
	auto* openLog = dialog.findChild<QToolButton*>(QStringLiteral("DiagnosticsOpenLog"));
	QVERIFY(openLog);
	QVERIFY(openLog->isEnabled());
	QVERIFY(!openLog->toolTip().isEmpty());

	auto* openCrash = dialog.findChild<QToolButton*>(QStringLiteral("DiagnosticsOpenCrash"));
	QVERIFY(openCrash);
	QVERIFY(openCrash->isEnabled());
	QVERIFY(!openCrash->toolTip().isEmpty());

	reporter.uninstall();
	logService.stop();
}

void TestDiagnostics::testWidget_ButtonsAreGlyphOnly() {
	DiagnosticsService service(nullptr);
	DiagnosticsWidget widget(&service);

	// Кнопки панели — только глиф и подсказка, без подписей.
	const QStringList objectNames = {
		QStringLiteral("DiagnosticsInfoButton"),
		QStringLiteral("DiagnosticsRefreshButton"),
		QStringLiteral("DiagnosticsBundleButton"),
		QStringLiteral("DiagnosticsUploadButton"),
	};

	for (const auto& objectName : objectNames) {
		auto* button = widget.findChild<QToolButton*>(objectName);
		QVERIFY2(button != nullptr, qPrintable(objectName));
		QVERIFY2(!button->toolTip().isEmpty(), qPrintable(objectName));
		QVERIFY2(button->text().size() <= 3, qPrintable(objectName));
	}
}

QTEST_MAIN(TestDiagnostics)
#include "test_diagnostics.moc"
