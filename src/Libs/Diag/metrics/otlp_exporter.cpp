#include "Libs/Diag/metrics/otlp_exporter.h"
#include "Libs/Diag/metrics/otlp_encoder.h"

#include <QEventLoop>
#include <QHostInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

namespace {

/// Базовый адрес из настроек превращается в конкретный эндпоинт OTLP.
QUrl buildMetricsUrl(const QString& endpoint) {
	QUrl url(endpoint);
	QString path = url.path();

	if (!path.endsWith(QLatin1String("/v1/metrics"))) {
		while (path.endsWith(QLatin1Char('/'))) {
			path.chop(1);
		}
		path += QLatin1String("/v1/metrics");
		url.setPath(path);
	}

	return url;
}

} // namespace

OtlpMetricExporter::OtlpMetricExporter(MetricsService* service, MetricsOptions options,
	QObject* parent)
	: QObject(parent)
	, service(service)
	, options(std::move(options)) {
}

void OtlpMetricExporter::start() {
	network = new QNetworkAccessManager(this);
	timer = new QTimer(this);
	timer->setInterval(options.intervalSeconds * 1000);
	QObject::connect(timer, &QTimer::timeout, this, &OtlpMetricExporter::send);
	timer->start();

	// Первая отправка сразу: проверка связи не ждёт целого интервала.
	send();
}

void OtlpMetricExporter::shutdown() {
	if (timer) {
		timer->stop();
		delete timer;
		timer = nullptr;
	}

	if (!network) {
		return;
	}

	// Последняя выгрузка: ждём ответа, но не дольше двух секунд —
	// выход из приложения не должен зависать из-за приёмника.
	QNetworkReply* reply = postSnapshot();
	if (reply) {
		QEventLoop loop;
		QTimer timeout;
		timeout.setSingleShot(true);
		QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
		QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
		timeout.start(2000);
		loop.exec();
	}

	delete network;
	network = nullptr;
}

void OtlpMetricExporter::send() {
	postSnapshot();
}

QNetworkReply* OtlpMetricExporter::postSnapshot() {
	if (!network) {
		return nullptr;
	}

	const auto snapshot = service->snapshot();
	if (snapshot.points.isEmpty()) {
		return nullptr;
	}

	OtlpResource resource;
	resource.serviceName = options.serviceName.isEmpty()
		? QStringLiteral("red-complex")
		: options.serviceName;
	resource.serviceVersion = options.serviceVersion;
	resource.serviceInstanceId = service->serviceInstanceId();
	resource.hostName = QHostInfo::localHostName();

	const auto body = OtlpMetricEncoder::encode(snapshot, resource);
	const int points = snapshot.points.size();

	QNetworkRequest request(buildMetricsUrl(options.endpoint));
	request.setHeader(QNetworkRequest::ContentTypeHeader,
		QStringLiteral("application/json"));
	request.setTransferTimeout(10000);

	if (!options.token.isEmpty()) {
		request.setRawHeader("Authorization",
			QByteArray("Bearer ") + options.token.toUtf8());
	}

	QNetworkReply* reply = network->post(request, body);

	QObject::connect(reply, &QNetworkReply::finished, this, [this, reply, points] {
		const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		const auto error = reply->error();
		const auto errorText = reply->errorString();
		const auto body = QString::fromUtf8(reply->readAll()).left(300);
		reply->deleteLater();

		const bool ok = error == QNetworkReply::NoError && status >= 200 && status < 300;
		if (ok) {
			service->noteExportSuccess(points);
			consecutiveFailures = 0;
			return;
		}

		service->noteExportFailure(QStringLiteral("HTTP %1: %2 %3")
			.arg(status).arg(errorText, body).trimmed());
		consecutiveFailures++;

		// Приёмник может быть просто не запущен: не засоряем журнал каждой
		// неудачей, но первая и каждая двадцатая видны.
		if (consecutiveFailures == 1 || consecutiveFailures % 20 == 0) {
			qWarning().noquote() << "Metrics export failed:" << buildMetricsUrl(options.endpoint).toString()
				<< status << errorText << body;
		}
	});

	return reply;
}
