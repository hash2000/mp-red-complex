#include "test_diag.h"
#include "Libs/Diag/breadcrumbs/breadcrumbs.h"
#include "Libs/Diag/log/log_record.h"
#include "Libs/Diag/log/log_redactor.h"
#include "Libs/Diag/log/log_ring_buffer_sink.h"
#include "Libs/Diag/log/log_rotating_file_sink.h"
#include "Libs/Diag/log/log_service.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTemporaryDir>

#include <thread>
#include <vector>

namespace {

int gForwardedMessages = 0;

} // namespace

void TestDiag::testRedactor_HidesWindowsUserPath() {
	LogRedactor redactor;
	const auto text = QStringLiteral("Cannot open C:\\Users\\TestUser\\Documents\\map.json");
	const auto result = redactor.redact(text);

	QVERIFY(!result.contains(QStringLiteral("TestUser")));
	QVERIFY(result.contains(QStringLiteral("<user>")));
}

void TestDiag::testRedactor_HidesHomePath() {
	LogRedactor redactor;
	const auto home = QDir::homePath();
	QVERIFY(!home.isEmpty());

	const auto result = redactor.redact(
		home + QStringLiteral("/projects/red-complex/main.cpp"));
	QVERIFY(!result.contains(home));
}

void TestDiag::testRedactor_HidesEmail() {
	LogRedactor redactor;
	const auto result = redactor.redact(
		QStringLiteral("contact user@example.com for details"));

	QVERIFY(!result.contains(QStringLiteral("user@example.com")));
	QVERIFY(result.contains(QStringLiteral("<email>")));
}

void TestDiag::testRedactor_HidesSecrets() {
	LogRedactor redactor;

	const auto token = redactor.redact(QStringLiteral("token=abc123secret"));
	QVERIFY(!token.contains(QStringLiteral("abc123secret")));
	QVERIFY(token.contains(QStringLiteral("<hidden>")));

	const auto password = redactor.redact(QStringLiteral("password=hunter2"));
	QVERIFY(!password.contains(QStringLiteral("hunter2")));

	const auto bearer = redactor.redact(
		QStringLiteral("Authorization: Bearer abc.def-ghi"));
	QVERIFY(!bearer.contains(QStringLiteral("abc.def-ghi")));
}

void TestDiag::testRedactor_KeepsOrdinaryText() {
	LogRedactor redactor;
	const auto text = QStringLiteral("Loaded 42 entities from map.dat in 13 ms");
	QCOMPARE(redactor.redact(text), text);
}

void TestDiag::testRedactor_TruncatesLongText() {
	LogRedactor redactor;
	const auto text = QString(LogRedactor::kMaxTextLength + 500, QLatin1Char('a'));
	const auto result = redactor.redact(text);

	QVERIFY(result.size() < text.size());
	QVERIFY(result.endsWith(QStringLiteral("[запись обрезана]")));
}

void TestDiag::testRingBuffer_KeepsLastRecords() {
	LogRingBufferSink sink(3);
	for (int index = 0; index < 5; index++) {
		LogRecord record;
		record.sequence = index;
		record.message = QString::number(index);
		sink.write(record);
	}

	const auto records = sink.records();
	QCOMPARE(records.size(), 3);
	QCOMPARE(records.at(0).sequence, qint64(2));
	QCOMPARE(records.at(2).sequence, qint64(4));
}

void TestDiag::testRingBuffer_WriteFromManyThreads() {
	LogRingBufferSink sink(1024);

	constexpr int threadCount = 8;
	constexpr int recordsPerThread = 100;

	std::vector<std::thread> threads;
	threads.reserve(threadCount);
	for (int threadIndex = 0; threadIndex < threadCount; threadIndex++) {
		threads.emplace_back([&sink, threadIndex] {
			for (int index = 0; index < recordsPerThread; index++) {
				LogRecord record;
				record.sequence = static_cast<qint64>(threadIndex) * recordsPerThread + index;
				sink.write(record);
			}
		});
	}

	for (auto& thread : threads) {
		thread.join();
	}

	QCOMPARE(sink.size(), threadCount * recordsPerThread);

	QSet<qint64> sequences;
	for (const auto& record : sink.records()) {
		sequences.insert(record.sequence);
	}
	QCOMPARE(sequences.size(), threadCount * recordsPerThread);
}

void TestDiag::testBreadcrumbs_KeepsLastItems() {
	Breadcrumbs breadcrumbs(3);
	for (int index = 0; index < 5; index++) {
		breadcrumbs.add(QStringLiteral("test"), QString::number(index));
	}

	const auto items = breadcrumbs.items();
	QCOMPARE(items.size(), 3);
	QCOMPARE(items.first().message, QStringLiteral("2"));
	QCOMPARE(items.last().message, QStringLiteral("4"));
}

void TestDiag::testBreadcrumbs_SerializesToJson() {
	Breadcrumbs breadcrumbs(3);
	QVariantMap data;
	data.insert(QStringLiteral("document"), QStringLiteral("map.json"));
	breadcrumbs.add(QStringLiteral("document"), QStringLiteral("opened"), data);

	const auto json = breadcrumbs.toJson();
	QCOMPARE(json.size(), 1);

	const auto object = json.first().toObject();
	QCOMPARE(object.value(QStringLiteral("category")).toString(), QStringLiteral("document"));
	QCOMPARE(object.value(QStringLiteral("message")).toString(), QStringLiteral("opened"));
	QCOMPARE(object.value(QStringLiteral("data")).toObject()
		.value(QStringLiteral("document")).toString(), QStringLiteral("map.json"));
}

void TestDiag::testFileSink_WritesJsonLines() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	LogRotatingFileSink::Options options;
	options.directory = directory.path();
	options.baseName = QStringLiteral("diag");
	options.maxFileSizeBytes = 64 * 1024;
	options.maxFiles = 3;

	LogRotatingFileSink sink(options);
	QVERIFY2(sink.isValid(), qPrintable(sink.errorString()));

	LogRecord record;
	record.timestamp = QDateTime::currentDateTimeUtc();
	record.level = LogLevel::Warning;
	record.message = QStringLiteral("first");
	sink.write(record);
	sink.flush();

	QFile file(sink.currentFilePath());
	QVERIFY(file.open(QIODevice::ReadOnly));

	const auto lines = QString::fromUtf8(file.readAll())
		.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
	QCOMPARE(lines.size(), 1);

	const auto json = QJsonDocument::fromJson(lines.first().toUtf8()).object();
	QCOMPARE(json.value(QStringLiteral("message")).toString(), QStringLiteral("first"));
	QCOMPARE(json.value(QStringLiteral("level")).toString(), QStringLiteral("warning"));
}

void TestDiag::testFileSink_RotatesAndKeepsFileLimit() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	LogRotatingFileSink::Options options;
	options.directory = directory.path();
	options.baseName = QStringLiteral("rotate");
	options.maxFileSizeBytes = 64 * 1024;
	options.maxFiles = 3;

	LogRotatingFileSink sink(options);
	QVERIFY2(sink.isValid(), qPrintable(sink.errorString()));

	const auto filler = QString(512, QLatin1Char('x'));
	for (int index = 0; index < 400; index++) {
		LogRecord record;
		record.timestamp = QDateTime::currentDateTimeUtc();
		record.message = filler;
		sink.write(record);
	}
	sink.flush();

	const auto files = sink.files();
	QVERIFY(files.size() >= 2);
	QVERIFY(files.size() <= options.maxFiles);
	QCOMPARE(QFileInfo(files.first()).fileName(), QStringLiteral("rotate.log"));
}

void TestDiag::testLogService_CapturesQtMessages() {
	LogService service;
	LogServiceOptions options;
	options.minimumLevel = LogLevel::Debug;
	QVERIFY2(service.start(options), qPrintable(service.lastError()));

	qWarning().noquote() << QLatin1String("diag marker");
	service.flush();

	const auto records = service.recentRecords();
	QVERIFY(!records.isEmpty());
	QVERIFY(records.last().message.contains(QStringLiteral("diag marker")));
	QCOMPARE(records.last().level, LogLevel::Warning);

	service.stop();
}

void TestDiag::testLogService_FiltersByLevel() {
	LogService service;
	LogServiceOptions options;
	options.minimumLevel = LogLevel::Warning;
	QVERIFY2(service.start(options), qPrintable(service.lastError()));

	qInfo().noquote() << QLatin1String("ignored info marker");
	qWarning().noquote() << QLatin1String("kept warning marker");

	bool foundInfo = false;
	bool foundWarning = false;
	for (const auto& record : service.recentRecords()) {
		if (record.message.contains(QStringLiteral("ignored info marker"))) {
			foundInfo = true;
		}
		if (record.message.contains(QStringLiteral("kept warning marker"))) {
			foundWarning = true;
		}
	}

	QVERIFY(!foundInfo);
	QVERIFY(foundWarning);

	service.stop();
}

void TestDiag::testLogService_RedactsMessages() {
	LogService service;
	LogServiceOptions options;
	options.minimumLevel = LogLevel::Debug;
	options.redact = true;
	QVERIFY2(service.start(options), qPrintable(service.lastError()));

	qWarning().noquote() << QLatin1String("opened C:/Users/TestUser/data.db");

	bool found = false;
	for (const auto& record : service.recentRecords()) {
		if (!record.message.contains(QStringLiteral("data.db"))) {
			continue;
		}
		found = true;
		QVERIFY(!record.message.contains(QStringLiteral("TestUser")));
	}

	QVERIFY(found);
	service.stop();
}

void TestDiag::testLogService_RejectsSecondInstance() {
	LogService first;
	QVERIFY2(first.start(), qPrintable(first.lastError()));

	LogService second;
	QVERIFY(!second.start());
	QVERIFY(!second.lastError().isEmpty());

	first.stop();
}

void TestDiag::testLogService_RestoresPreviousHandler() {
	gForwardedMessages = 0;
	const auto previous = qInstallMessageHandler(
		[](QtMsgType, const QMessageLogContext&, const QString&) {
			gForwardedMessages++;
		});

	{
		LogService service;
		QVERIFY2(service.start(), qPrintable(service.lastError()));
		qInfo().noquote() << QLatin1String("through service");
		service.stop();
	}

	qInfo().noquote() << QLatin1String("after service");
	qInstallMessageHandler(previous);

	QVERIFY(gForwardedMessages >= 2);
}

void TestDiag::testLogService_FlushesEarlyRecordsToFile() {
	QTemporaryDir directory;
	QVERIFY(directory.isValid());

	LogService service;
	LogServiceOptions options;
	options.minimumLevel = LogLevel::Debug;
	QVERIFY2(service.start(options), qPrintable(service.lastError()));

	// Запись до подключения файла должна оказаться в файле после подключения.
	qInfo().noquote() << QLatin1String("early startup marker");

	LogFileOptions fileOptions;
	fileOptions.directory = directory.path();
	fileOptions.baseName = QStringLiteral("early");
	QVERIFY2(service.enableFileLogging(fileOptions), qPrintable(service.lastError()));

	const auto files = service.logFiles();
	QVERIFY(!files.isEmpty());

	QFile file(files.first());
	QVERIFY(file.open(QIODevice::ReadOnly));
	const auto content = QString::fromUtf8(file.readAll());

	QVERIFY(content.contains(QStringLiteral("early startup marker")));

	service.stop();
}

QTEST_MAIN(TestDiag)
