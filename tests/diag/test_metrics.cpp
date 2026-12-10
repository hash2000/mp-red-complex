#include "test_diag.h"
#include "Libs/Diag/log/log_service.h"
#include "Libs/Diag/metrics/metric_types.h"
#include "Libs/Diag/metrics/metrics_service.h"
#include "Libs/Diag/metrics/otlp_encoder.h"

#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>

namespace {

const MetricPoint* findPoint(const MetricSnapshot& snapshot, const QString& name,
	const QVariantMap& attributes = {}) {
	for (const auto& point : snapshot.points) {
		if (point.name == name && point.attributes == attributes) {
			return &point;
		}
	}
	return nullptr;
}

qint64 counterValue(const MetricSnapshot& snapshot, const QString& name,
	const QVariantMap& attributes = {}) {
	const auto* point = findPoint(snapshot, name, attributes);
	return point ? point->intValue : 0;
}

/// Минимальный HTTP-приёмник: забирает один POST целиком и отвечает 200.
class MetricsReceiver : public QObject {
public:
	explicit MetricsReceiver(QObject* parent = nullptr)
		: QObject(parent) {
		QObject::connect(&server, &QTcpServer::newConnection, this, [this] {
			while (auto* socket = server.nextPendingConnection()) {
				socket->setParent(this);
				QObject::connect(socket, &QTcpSocket::readyRead, this,
					[this, socket] { onReadyRead(socket); });
			}
		});
	}

	bool listen() {
		return server.listen(QHostAddress::LocalHost, 0);
	}

	quint16 port() const {
		return server.serverPort();
	}

	bool received() const {
		return received_;
	}

	QByteArray path() const {
		return path_;
	}

	QByteArray contentType() const {
		return contentType_;
	}

	QByteArray body() const {
		return body_;
	}

private:
	void onReadyRead(QTcpSocket* socket) {
		buffer += socket->readAll();

		const int headerEnd = buffer.indexOf("\r\n\r\n");
		if (headerEnd < 0) {
			return;
		}

		const auto headers = buffer.left(headerEnd);
		int contentLength = 0;
		const auto lines = headers.split('\n');
		for (const auto& rawLine : lines) {
			const auto line = rawLine.trimmed();
			if (line.toLower().startsWith("content-length:")) {
				contentLength = line.mid(15).trimmed().toInt();
			}
			if (line.toLower().startsWith("content-type:")) {
				contentType_ = line.mid(13).trimmed();
			}
		}

		const auto requestLine = lines.value(0).trimmed();
		const auto parts = requestLine.split(' ');
		if (parts.size() >= 2) {
			path_ = parts.at(1);
		}

		if (buffer.size() < headerEnd + 4 + contentLength) {
			return;
		}

		body_ = buffer.mid(headerEnd + 4, contentLength);
		received_ = true;

		socket->write("HTTP/1.1 200 OK\r\n"
			"Content-Type: application/json\r\n"
			"Content-Length: 2\r\n"
			"Connection: close\r\n"
			"\r\n"
			"{}");
		socket->disconnectFromHost();
	}

	QTcpServer server;
	QByteArray buffer;
	QByteArray path_;
	QByteArray contentType_;
	QByteArray body_;
	bool received_ = false;
};

} // namespace

void TestDiag::testMetrics_CounterGaugeAndProviders() {
	MetricsService metrics;
	MetricsOptions options;
	options.endpoint.clear(); // только реестр
	QVERIFY(metrics.start(options));
	QVERIFY(metrics.isRunning());
	QVERIFY(!metrics.isExporting());

	auto counter = metrics.counter(QStringLiteral("test.requests"), QStringLiteral("1"),
		QStringLiteral("Запросы"), { { QStringLiteral("kind"), QStringLiteral("probe") } });
	QVERIFY(counter.isValid());
	counter.add(2);
	counter.add();

	auto gauge = metrics.gauge(QStringLiteral("test.queue"), 3.5, QStringLiteral("1"),
		QStringLiteral("Очередь"));
	gauge.set(7.0);

	metrics.addGaugeProvider(QStringLiteral("test.uptime"), QStringLiteral("s"),
		QStringLiteral("Время"), [] { return 12.0; });

	const auto snapshot = metrics.snapshot();
	QVERIFY(snapshot.timestampMs > 0);
	QCOMPARE(counterValue(snapshot, QStringLiteral("test.requests"),
		{ { QStringLiteral("kind"), QStringLiteral("probe") } }), qint64(3));

	const auto* queue = findPoint(snapshot, QStringLiteral("test.queue"));
	QVERIFY(queue);
	QCOMPARE(queue->doubleValue, 7.0);
	QVERIFY(queue->isGauge);

	const auto* uptime = findPoint(snapshot, QStringLiteral("test.uptime"));
	QVERIFY(uptime);
	QCOMPARE(uptime->doubleValue, 12.0);

	// Системные измерения регистрируются вместе с сервисом.
	QVERIFY(findPoint(snapshot, QStringLiteral("redcomplex.process.uptime")));
	QVERIFY(findPoint(snapshot, QStringLiteral("redcomplex.process.memory.rss")));

	metrics.stop();
	QVERIFY(!metrics.isRunning());

	// Дескриптор переживает остановку сервиса: значение не теряется.
	QCOMPARE(counter.value(), qint64(3));
}

void TestDiag::testMetrics_EncoderBuildsOtlpJson() {
	MetricSnapshot snapshot;
	snapshot.timestampMs = 1700000000000;

	MetricPoint counter;
	counter.name = QStringLiteral("test.counter");
	counter.unit = QStringLiteral("1");
	counter.description = QStringLiteral("Счётчик");
	counter.startMs = 1699999999000;
	counter.timeMs = 1700000000000;
	counter.attributes = { { QStringLiteral("kind"), QStringLiteral("probe") } };
	counter.intValue = 5;
	snapshot.points.append(counter);

	MetricPoint gauge;
	gauge.name = QStringLiteral("test.gauge");
	gauge.isGauge = true;
	gauge.startMs = 1699999999000;
	gauge.timeMs = 1700000000000;
	gauge.doubleValue = 1.5;
	snapshot.points.append(gauge);

	OtlpResource resource;
	resource.serviceName = QStringLiteral("red-complex");
	resource.serviceVersion = QStringLiteral("1.2.3");
	resource.serviceInstanceId = QStringLiteral("instance");
	resource.hostName = QStringLiteral("host");

	const auto payload = OtlpMetricEncoder::encode(snapshot, resource);
	const auto root = QJsonDocument::fromJson(payload).object();

	const auto resourceMetrics = root.value(QStringLiteral("resourceMetrics")).toArray();
	QCOMPARE(resourceMetrics.size(), 1);
	const auto resourceObject = resourceMetrics.at(0).toObject();

	const auto attributes = resourceObject.value(QStringLiteral("resource"))
		.toObject().value(QStringLiteral("attributes")).toArray();
	bool hasServiceName = false;
	for (const auto& attribute : attributes) {
		const auto object = attribute.toObject();
		if (object.value(QStringLiteral("key")).toString() == QLatin1String("service.name")) {
			hasServiceName = object.value(QStringLiteral("value")).toObject()
				.value(QStringLiteral("stringValue")).toString() == QLatin1String("red-complex");
		}
	}
	QVERIFY(hasServiceName);

	const auto scopeMetrics = resourceObject.value(QStringLiteral("scopeMetrics")).toArray();
	QCOMPARE(scopeMetrics.size(), 1);
	const auto scope = scopeMetrics.at(0).toObject().value(QStringLiteral("scope")).toObject();
	QCOMPARE(scope.value(QStringLiteral("name")).toString(), QStringLiteral("redcomplex.diag"));

	const auto metrics = scopeMetrics.at(0).toObject()
		.value(QStringLiteral("metrics")).toArray();
	QCOMPARE(metrics.size(), 2);

	const auto counterObject = metrics.at(0).toObject();
	QCOMPARE(counterObject.value(QStringLiteral("name")).toString(),
		QStringLiteral("test.counter"));
	const auto sum = counterObject.value(QStringLiteral("sum")).toObject();
	QCOMPARE(sum.value(QStringLiteral("aggregationTemporality")).toInt(), 2);
	QCOMPARE(sum.value(QStringLiteral("isMonotonic")).toBool(), true);
	const auto counterPoint = sum.value(QStringLiteral("dataPoints")).toArray().at(0).toObject();
	QCOMPARE(counterPoint.value(QStringLiteral("asInt")).toString(), QStringLiteral("5"));

	const auto gaugeObject = metrics.at(1).toObject();
	const auto gaugePoints = gaugeObject.value(QStringLiteral("gauge")).toObject()
		.value(QStringLiteral("dataPoints")).toArray();
	QCOMPARE(gaugePoints.at(0).toObject().value(QStringLiteral("asDouble")).toDouble(), 1.5);
}

void TestDiag::testMetrics_LogServiceCountsRecords() {
	MetricsService metrics;
	MetricsOptions options;
	options.endpoint.clear();
	QVERIFY(metrics.start(options));

	LogService log;
	LogServiceOptions logOptions;
	logOptions.minimumLevel = LogLevel::Debug;
	QVERIFY(log.start(logOptions));

	qInfo("metrics probe info");
	qWarning("metrics probe warning");
	log.addBreadcrumb(QStringLiteral("test"), QStringLiteral("probe"));

	const auto snapshot = metrics.snapshot();
	QCOMPARE(counterValue(snapshot, QStringLiteral("redcomplex.log.records"),
		{ { QStringLiteral("level"), QStringLiteral("info") } }), qint64(1));
	QCOMPARE(counterValue(snapshot, QStringLiteral("redcomplex.log.records"),
		{ { QStringLiteral("level"), QStringLiteral("warning") } }), qint64(1));
	QCOMPARE(counterValue(snapshot, QStringLiteral("redcomplex.log.breadcrumbs")), qint64(1));

	log.stop();
	metrics.stop();
}

void TestDiag::testMetrics_ExporterPostsSnapshot() {
	MetricsReceiver receiver;
	QVERIFY(receiver.listen());

	MetricsService metrics;
	auto counter = metrics.counter(QStringLiteral("test.exported"), QStringLiteral("1"),
		QStringLiteral("Отправленные"));
	counter.add(7);

	MetricsOptions options;
	options.endpoint = QStringLiteral("http://127.0.0.1:%1").arg(receiver.port());
	options.intervalSeconds = 1;
	options.serviceName = QStringLiteral("test-app");
	options.serviceVersion = QStringLiteral("0.0.0");

	QVERIFY(metrics.start(options));
	QVERIFY(metrics.isExporting());

	QTRY_VERIFY_WITH_TIMEOUT(receiver.received(), 15000);
	QVERIFY(receiver.path().endsWith("/v1/metrics"));
	QVERIFY(receiver.contentType().startsWith("application/json"));

	const auto body = QJsonDocument::fromJson(receiver.body()).object();
	QVERIFY(body.contains(QStringLiteral("resourceMetrics")));
	QVERIFY(receiver.body().contains("test.exported"));

	QTRY_VERIFY_WITH_TIMEOUT(metrics.exportedBatches() >= 1, 5000);
	QVERIFY(metrics.exportedPoints() >= 1);
	QVERIFY(metrics.lastError().isEmpty());

	metrics.stop();
}
