#include "Libs/Diag/crash/crash_uploader.h"
#include "Libs/Diag/crash/crash_report.h"
#include "Libs/Diag/metrics/metrics_service.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSet>
#include <QTimer>
#include <QUuid>

#include <atomic>

namespace {

std::atomic<CrashReportUploader*> gActiveUploader{ nullptr };

constexpr auto kReportFieldName = "report";
constexpr auto kDumpFieldName = "dump";

QByteArray multipartField(const QByteArray& boundary, const char* fieldName,
	const QString& fileName, const QByteArray& contentType, const QByteArray& data) {
	QByteArray field;
	field.append("--");
	field.append(boundary);
	field.append("\r\n");
	field.append("Content-Disposition: form-data; name=\"");
	field.append(fieldName);
	field.append("\"; filename=\"");
	field.append(fileName.toUtf8());
	field.append("\"\r\n");
	field.append("Content-Type: ");
	field.append(contentType);
	field.append("\r\n\r\n");
	field.append(data);
	field.append("\r\n");
	return field;
}

} // namespace

class CrashReportUploader::Private {
public:
	CrashReportUploader* q = nullptr;
	CrashUploaderOptions options;
	QTimer* timer = nullptr;
	QNetworkAccessManager* manager = nullptr;
	QHash<QString, int> attempts;
	QSet<QString> inFlight;
	bool active = false;
	bool busy = false;

	QString nextPendingReport() const;
	bool post(const QString& reportPath);
	void moveToUploaded(const QString& reportPath);
};

QString CrashReportUploader::Private::nextPendingReport() const {
	const auto reports = scanCrashReports(options.directory);
	for (const auto& report : reports) {
		if (inFlight.contains(report.reportPath)) {
			continue;
		}
		if (attempts.value(report.reportPath) >= options.maxAttempts) {
			continue;
		}
		return report.reportPath;
	}
	return {};
}

bool CrashReportUploader::Private::post(const QString& reportPath) {
	QFile reportFile(reportPath);
	if (!reportFile.open(QIODevice::ReadOnly)) {
		return false;
	}
	const auto reportData = reportFile.readAll();

	QByteArray dumpData;
	const auto dumpPath = QFileInfo(reportPath).absoluteDir().absoluteFilePath(
		QFileInfo(reportPath).completeBaseName() + QStringLiteral(".dmp"));
	QFile dumpFile(dumpPath);
	if (dumpFile.open(QIODevice::ReadOnly)) {
		dumpData = dumpFile.readAll();
	}

	const auto boundary = QUuid::createUuid().toString(QUuid::WithoutBraces).toUtf8();

	QByteArray body;
	body.append(multipartField(boundary, kReportFieldName,
		QFileInfo(reportPath).fileName(), "application/json", reportData));
	if (!dumpData.isEmpty()) {
		body.append(multipartField(boundary, kDumpFieldName,
			QFileInfo(dumpPath).fileName(), "application/octet-stream", dumpData));
	}
	body.append("--");
	body.append(boundary);
	body.append("--\r\n");

	QNetworkRequest request(options.endpoint);
	request.setHeader(QNetworkRequest::ContentTypeHeader,
		QStringLiteral("multipart/form-data; boundary=%1").arg(QString::fromUtf8(boundary)));
	request.setHeader(QNetworkRequest::UserAgentHeader,
		QStringLiteral("RedComplex-Diag/1.0"));
	request.setTransferTimeout(60000);

	if (!options.token.isEmpty()) {
		request.setRawHeader("X-Diag-Token", options.token.toUtf8());
	}

	auto* reply = manager->post(request, body);
	reply->setProperty("reportPath", reportPath);

	inFlight.insert(reportPath);

	QObject::connect(reply, &QNetworkReply::finished, q, [this, reply] {
		const auto path = reply->property("reportPath").toString();
		const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		const auto networkError = reply->error();
		const auto errorText = reply->errorString();

		inFlight.remove(path);
		busy = false;

		if (networkError == QNetworkReply::NoError && status >= 200 && status < 300) {
			moveToUploaded(path);
			emit q->reportUploaded(path);

			if (auto* metrics = MetricsService::active()) {
				metrics->addCounter(QStringLiteral("redcomplex.uploader.batches"), 1,
					QStringLiteral("1"), QStringLiteral("Отправки отчётов"),
					{ { QStringLiteral("result"), QStringLiteral("ok") } });
			}
		}
		else {
			attempts[path] += 1;
			emit q->uploadFailed(path, errorText);

			if (auto* metrics = MetricsService::active()) {
				metrics->addCounter(QStringLiteral("redcomplex.uploader.batches"), 1,
					QStringLiteral("1"), QStringLiteral("Отправки отчётов"),
					{ { QStringLiteral("result"), QStringLiteral("failed") } });
			}
		}

		reply->deleteLater();
	});

	return true;
}

void CrashReportUploader::Private::moveToUploaded(const QString& reportPath) {
	const QDir directory(options.directory);
	if (!directory.mkpath(QStringLiteral("uploaded"))) {
		return;
	}

	const QDir uploaded(directory.absoluteFilePath(QStringLiteral("uploaded")));
	const auto baseName = QFileInfo(reportPath).completeBaseName();

	QFile::remove(uploaded.absoluteFilePath(baseName + QStringLiteral(".json")));
	QFile::remove(uploaded.absoluteFilePath(baseName + QStringLiteral(".dmp")));

	QFile::rename(reportPath, uploaded.absoluteFilePath(baseName + QStringLiteral(".json")));
	QFile::rename(directory.absoluteFilePath(baseName + QStringLiteral(".dmp")),
		uploaded.absoluteFilePath(baseName + QStringLiteral(".dmp")));
}

CrashReportUploader::CrashReportUploader(QObject* parent)
	: QObject(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
}

CrashReportUploader::~CrashReportUploader() {
	stop();
}

bool CrashReportUploader::start(const CrashUploaderOptions& options) {
	if (d->active) {
		return true;
	}

	if (!options.endpoint.isValid() || options.directory.trimmed().isEmpty()) {
		return false;
	}

	if (options.endpoint.scheme() != QStringLiteral("http")
		&& options.endpoint.scheme() != QStringLiteral("https")) {
		return false;
	}

	if (!QDir().mkpath(options.directory)) {
		return false;
	}

	d->options = options;
	d->attempts.clear();
	d->inFlight.clear();
	d->busy = false;

	d->manager = new QNetworkAccessManager(this);

	// Локальный приёмник (тесты, собственный агент) не должен уходить через
	// системный прокси.
	const QHostAddress address(options.endpoint.host());
	if (address.isLoopback()) {
		d->manager->setProxy(QNetworkProxy(QNetworkProxy::NoProxy));
	}

	d->timer = new QTimer(this);
	d->timer->setInterval(qMax(options.intervalSeconds, 10) * 1000);
	connect(d->timer, &QTimer::timeout, this, [this] { uploadPending(); });
	d->timer->start();

	d->active = true;
	gActiveUploader.store(this, std::memory_order_release);

	// Первая попытка — после запуска цикла событий, чтобы не задерживать старт.
	QTimer::singleShot(0, this, [this] { uploadPending(); });
	return true;
}

void CrashReportUploader::stop() {
	if (!d->active) {
		return;
	}

	d->active = false;

	CrashReportUploader* expected = this;
	gActiveUploader.compare_exchange_strong(expected, nullptr,
		std::memory_order_acq_rel);

	if (d->timer) {
		d->timer->stop();
		d->timer->deleteLater();
		d->timer = nullptr;
	}
}

bool CrashReportUploader::isActive() const {
	return d->active;
}

QUrl CrashReportUploader::endpoint() const {
	return d->options.endpoint;
}

CrashReportUploader* CrashReportUploader::active() {
	return gActiveUploader.load(std::memory_order_acquire);
}

void CrashReportUploader::uploadPending() {
	if (!d->active || d->busy) {
		return;
	}

	const auto reportPath = d->nextPendingReport();
	if (reportPath.isEmpty()) {
		return;
	}

	d->busy = true;
	if (!d->post(reportPath)) {
		d->busy = false;
		d->attempts[reportPath] += 1;
		emit uploadFailed(reportPath, QStringLiteral("Не удалось прочитать отчёт"));
	}
}
