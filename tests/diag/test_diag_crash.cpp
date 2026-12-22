#include "test_diag.h"
#include "Libs/Diag/breadcrumbs/breadcrumbs.h"
#include "Libs/Diag/crash/crash_report.h"
#include "Libs/Diag/crash/crash_reporter.h"
#include "Libs/Diag/crash/crash_uploader.h"
#include "Libs/Diag/crash/wer_support.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>
#include <QtEndian>

#include <optional>

namespace {

/// Типы потоков minidump: 3 — ThreadList, 6 — ExceptionStream.
QVector<quint32> dumpStreamTypes(const QString& path) {
	QVector<quint32> types;

	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return types;
	}

	const auto data = file.readAll();
	if (data.size() < 32) {
		return types;
	}

	const auto count = qFromLittleEndian<quint32>(data.constData() + 8);
	const auto directoryRva = qFromLittleEndian<quint32>(data.constData() + 12);

	for (quint32 index = 0; index < count; index++) {
		const auto offset = static_cast<int>(directoryRva + index * 12);
		if (offset + 4 > data.size()) {
			break;
		}
		types.append(qFromLittleEndian<quint32>(data.constData() + offset));
	}

	return types;
}

/// Запускает вспомогательный процесс с выбранным способом падения.
std::optional<CrashReportInfo> runCrashHelper(const QString& directory,
	const QString& mode) {
	QProcess process;
	auto environment = QProcessEnvironment::systemEnvironment();
	environment.insert(QStringLiteral("PATH"),
		QCoreApplication::applicationDirPath() + QLatin1Char(';')
			+ environment.value(QStringLiteral("PATH")));
	process.setProcessEnvironment(environment);
	process.start(QStringLiteral(TEST_CRASH_HELPER), { directory, mode });

	if (!process.waitForStarted(15000)) {
		return std::nullopt;
	}
	if (!process.waitForFinished(120000)) {
		process.kill();
		return std::nullopt;
	}

	const auto reports = scanCrashReports(directory);
	if (reports.isEmpty()) {
		return std::nullopt;
	}

	return reports.first();
}

/// Создаёт пару json+dmp, как это сделал бы аварийный обработчик.
QString writeFakeCrashReport(const QString& directory, qint64 timestampMs, qint64 pid,
	const QString& kind = QStringLiteral("manual")) {
	CrashReportInfo info;
	info.kind = kind;
	info.summary = QStringLiteral("test report");
	info.timestampMs = timestampMs;
	info.pid = pid;
	info.application = QStringLiteral("test-app");
	info.baseName = crashReportBaseName(timestampMs, pid);

	const QDir dir(directory);
	info.reportPath = dir.absoluteFilePath(info.baseName + QStringLiteral(".json"));
	info.dumpPath = dir.absoluteFilePath(info.baseName + QStringLiteral(".dmp"));

	QFile report(info.reportPath);
	if (report.open(QIODevice::WriteOnly)) {
		report.write(QJsonDocument(info.toJson()).toJson(QJsonDocument::Indented));
	}

	QFile dump(info.dumpPath);
	if (dump.open(QIODevice::WriteOnly)) {
		dump.write("MDMP");
	}

	return info.baseName;
}

} // namespace

void TestDiag::testCrash_WritesMinidumpForCurrentProcess() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	CrashReporter reporter;
	CrashReporterOptions options;
	options.directory = directory.path();
	options.applicationName = QStringLiteral("test-app");
	options.hangTimeoutSeconds = 0;
	QVERIFY(reporter.install(options));

	const auto report = reporter.captureDump(QStringLiteral("manual"),
		QStringLiteral("test dump"));
	QVERIFY(report.has_value());
	QVERIFY(QFileInfo::exists(report->reportPath));
	QVERIFY(QFileInfo::exists(report->dumpPath));

	QFile dump(report->dumpPath);
	QVERIFY(dump.open(QIODevice::ReadOnly));
	QCOMPARE(dump.read(4), QByteArray("MDMP", 4));

	QFile json(report->reportPath);
	QVERIFY(json.open(QIODevice::ReadOnly));
	const auto object = QJsonDocument::fromJson(json.readAll()).object();
	QCOMPARE(object.value(QStringLiteral("kind")).toString(), QStringLiteral("manual"));
	QCOMPARE(object.value(QStringLiteral("application")).toString(),
		QStringLiteral("test-app"));

	reporter.uninstall();
}

void TestDiag::testCrash_ReportsAreScannedAndPruned() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	const auto now = QDateTime::currentMSecsSinceEpoch();
	const auto oldest = writeFakeCrashReport(directory.path(), now - 3000, 1);
	const auto middle = writeFakeCrashReport(directory.path(), now - 2000, 2);
	const auto newest = writeFakeCrashReport(directory.path(), now - 1000, 3);

	const auto reports = scanCrashReports(directory.path());
	QCOMPARE(reports.size(), 3);
	QCOMPARE(reports.first().baseName, newest);

	pruneCrashReports(directory.path(), 2);

	const auto remaining = scanCrashReports(directory.path());
	QCOMPARE(remaining.size(), 2);
	QCOMPARE(remaining.first().baseName, newest);
	QCOMPARE(remaining.last().baseName, middle);
	QVERIFY(!QFileInfo::exists(directory.filePath(oldest + QStringLiteral(".json"))));
	QVERIFY(!QFileInfo::exists(directory.filePath(oldest + QStringLiteral(".dmp"))));
}

void TestDiag::testCrash_DetectsPreviousSession() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	const auto now = QDateTime::currentMSecsSinceEpoch();
	const auto previous = writeFakeCrashReport(directory.path(), now - 60000, 41,
		QStringLiteral("unhandled-exception"));

	CrashReporter reporter;
	CrashReporterOptions options;
	options.directory = directory.path();
	options.applicationName = QStringLiteral("test-app");
	options.hangTimeoutSeconds = 0;
	QVERIFY(reporter.install(options));

	const auto detected = reporter.previousSessionReport();
	QVERIFY(detected.has_value());
	QCOMPARE(detected->baseName, previous);
	QCOMPARE(detected->kind, QStringLiteral("unhandled-exception"));

	// Отчёт текущей сессии не считается отчётом предыдущей.
	const auto current = reporter.captureDump(QStringLiteral("manual"));
	QVERIFY(current.has_value());
	const auto again = reporter.previousSessionReport();
	QVERIFY(again.has_value());
	QCOMPARE(again->baseName, previous);

	reporter.uninstall();
}

void TestDiag::testCrash_HangWatchdogWritesReport() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	CrashReporter reporter;
	CrashReporterOptions options;
	options.directory = directory.path();
	options.applicationName = QStringLiteral("test-app");
	options.hangTimeoutSeconds = 1;
	QVERIFY(reporter.install(options));

	// Цикл событий работает: heartbeat идёт, отчёта быть не должно.
	QTest::qWait(1500);
	for (const auto& report : reporter.reports()) {
		QVERIFY(report.kind != QStringLiteral("hang"));
	}

	// Блокируем поток событий дольше порога: watchdog обязан снять дамп.
	QThread::msleep(2600);

	bool hangDetected = false;
	for (int attempt = 0; attempt < 40 && !hangDetected; attempt++) {
		QTest::qWait(250);
		for (const auto& report : reporter.reports()) {
			if (report.kind == QStringLiteral("hang")) {
				hangDetected = true;
				QVERIFY(report.hasDump());
			}
		}
	}

	QVERIFY(hangDetected);
	reporter.uninstall();
}

void TestDiag::testCrash_HelperProcessCrashProducesDump() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	QProcess process;
	auto environment = QProcessEnvironment::systemEnvironment();
	environment.insert(QStringLiteral("PATH"),
		QCoreApplication::applicationDirPath() + QLatin1Char(';')
			+ environment.value(QStringLiteral("PATH")));
	process.setProcessEnvironment(environment);
	process.start(QStringLiteral(TEST_CRASH_HELPER), { directory.path() });

	QVERIFY2(process.waitForStarted(15000), qPrintable(process.errorString()));
	QVERIFY(process.waitForFinished(60000));

	const auto reports = scanCrashReports(directory.path());
	QVERIFY(!reports.isEmpty());

	const auto& report = reports.first();
	QCOMPARE(report.kind, QStringLiteral("unhandled-exception"));
	QVERIFY2(report.hasDump(), qPrintable(report.reportPath));

	QFile dump(report.dumpPath);
	QVERIFY(dump.open(QIODevice::ReadOnly));
	QCOMPARE(dump.read(4), QByteArray("MDMP", 4));
}

void TestDiag::testCrash_FastFailProducesReport() {
	// Fast-fail обходит SEH-фильтр: отчёт пишет внешний обработчик,
	// который видит второе прохождение исключения.
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	const auto report = runCrashHelper(directory.path(), QStringLiteral("fast-fail"));
	QVERIFY(report.has_value());
	QCOMPARE(report->kind, QStringLiteral("fast-fail"));
	QVERIFY2(report->hasDump(), qPrintable(report->reportPath));
	QVERIFY(report->exceptionCode == 0xC0000602 || report->exceptionCode == 0xC0000409);

	const auto types = dumpStreamTypes(report->dumpPath);
	QVERIFY2(types.contains(3), "нет ThreadListStream");
	QVERIFY2(types.contains(6), "нет ExceptionStream");
}

void TestDiag::testCrash_StackOverflowProducesReport() {
	// Переполнение стека: дамп снимается на втором прохождении исключения,
	// пока процесс жив, поэтому стеки потоков сохраняются.
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	const auto report = runCrashHelper(directory.path(), QStringLiteral("stack-overflow"));
	QVERIFY(report.has_value());
	QCOMPARE(report->kind, QStringLiteral("stack-overflow"));
	QVERIFY2(report->hasDump(), qPrintable(report->reportPath));
	QCOMPARE(report->exceptionCode, qint64(0xC00000FD));

	const auto types = dumpStreamTypes(report->dumpPath);
	QVERIFY2(types.contains(3), "нет ThreadListStream");
	QVERIFY2(types.contains(6), "нет ExceptionStream");
}

void TestDiag::testWer_ImportsDumpsOnceAndSkipsHandledCrashes() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	const auto werFolder = directory.filePath(QStringLiteral("wer"));
	const auto crashesFolder = directory.filePath(QStringLiteral("crashes"));
	QVERIFY(QDir().mkpath(werFolder));
	QVERIFY(QDir().mkpath(crashesFolder));

	const auto exeName = QFileInfo(QCoreApplication::applicationFilePath()).fileName();
	const auto dumpPath = QDir(werFolder).absoluteFilePath(
		QStringLiteral("%1.4242.dmp").arg(exeName));

	QFile dump(dumpPath);
	QVERIFY(dump.open(QIODevice::WriteOnly));
	dump.write("MDMP");
	dump.close();

	WerSettings settings;
	settings.localDumpsConfigured = true;
	settings.dumpFolder = werFolder;

	const auto imported = WerSupport::importDumps(crashesFolder, 5, settings);
	QCOMPARE(imported.size(), 1);
	QCOMPARE(imported.first().kind, QStringLiteral("wer-dump"));
	QVERIFY(imported.first().hasDump());

	// Повторный импорт не дублирует отчёт.
	QVERIFY(WerSupport::importDumps(crashesFolder, 5, settings).isEmpty());

	// Дамп, для которого обработчик уже написал отчёт (тот же pid и время),
	// не импортируется: иначе один сбой давал бы два отчёта.
	const auto handledDump = QDir(werFolder).absoluteFilePath(
		QStringLiteral("%1.5151.dmp").arg(exeName));
	QFile handled(handledDump);
	QVERIFY(handled.open(QIODevice::WriteOnly));
	handled.write("MDMP");
	handled.close();

	writeFakeCrashReport(crashesFolder,
		QDateTime::currentMSecsSinceEpoch(), 5151,
		QStringLiteral("unhandled-exception"));

	QVERIFY(WerSupport::importDumps(crashesFolder, 5, settings).isEmpty());
}

void TestDiag::testCrash_BreadcrumbsJournalSurvivesRestart() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	const auto path = directory.filePath(QStringLiteral("breadcrumbs.jsonl"));
	{
		Breadcrumbs breadcrumbs(4);
		breadcrumbs.enableJournal(path);
		breadcrumbs.add(QStringLiteral("ui"), QStringLiteral("opened document"),
			{ { QStringLiteral("document"), QStringLiteral("map.json") } });
		breadcrumbs.add(QStringLiteral("net"), QStringLiteral("connected"));
	}

	QFile file(path);
	QVERIFY(file.open(QIODevice::ReadOnly));
	const auto lines = QString::fromUtf8(file.readAll())
		.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
	QCOMPARE(lines.size(), 2);

	const auto first = QJsonDocument::fromJson(lines.first().toUtf8()).object();
	QCOMPARE(first.value(QStringLiteral("category")).toString(), QStringLiteral("ui"));
	QCOMPARE(first.value(QStringLiteral("data")).toObject()
		.value(QStringLiteral("document")).toString(), QStringLiteral("map.json"));
}

void TestDiag::testUploader_UploadsReportToServer() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	const auto baseName = writeFakeCrashReport(directory.path(),
		QDateTime::currentMSecsSinceEpoch(), 7, QStringLiteral("unhandled-exception"));

	QTcpServer server;
	QVERIFY(server.listen(QHostAddress::LocalHost));

	QByteArray request;
	bool replied = false;

	QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
		while (server.hasPendingConnections()) {
			auto* socket = server.nextPendingConnection();
			QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
				request.append(socket->readAll());

				if (replied) {
					return;
				}

				const auto headerEnd = request.indexOf("\r\n\r\n");
				if (headerEnd < 0) {
					return;
				}

				int contentLength = 0;
				const auto headers = request.left(headerEnd).split('\n');
				for (const auto& header : headers) {
					const auto line = header.trimmed();
					if (line.toLower().startsWith("content-length:")) {
						contentLength = line.mid(15).trimmed().toInt();
					}
				}

				if (contentLength <= 0 || request.size() < headerEnd + 4 + contentLength) {
					return;
				}

				replied = true;
				socket->write("HTTP/1.1 200 OK\r\nContent-Length: 0\r\n"
					"Connection: close\r\n\r\n");
				socket->flush();
			});
		}
	});

	CrashUploaderOptions options;
	options.endpoint = QUrl(QStringLiteral("http://127.0.0.1:%1/upload")
		.arg(server.serverPort()));
	options.directory = directory.path();
	options.intervalSeconds = 10;

	CrashReportUploader uploader;
	QVERIFY(uploader.start(options));

	QTRY_VERIFY_WITH_TIMEOUT(replied, 15000);
	QVERIFY(request.startsWith("POST /upload"));
	QVERIFY(request.contains("Content-Disposition: form-data; name=\"report\""));
	QVERIFY(request.contains("Content-Disposition: form-data; name=\"dump\""));

	const auto uploadedPath = directory.filePath(
		QStringLiteral("uploaded/") + baseName + QStringLiteral(".json"));
	QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(uploadedPath), 5000);
	QVERIFY(!QFileInfo::exists(directory.filePath(baseName + QStringLiteral(".json"))));

	uploader.stop();
}
