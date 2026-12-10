#pragma once
#include "Libs/Diag/metrics/metrics_service.h"

#include <QObject>
#include <QString>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

/// Экспортёр OTLP/HTTP: живёт в отдельном потоке со своим event loop,
/// поэтому зависание интерфейса не останавливает отправку.
class OtlpMetricExporter : public QObject {
	Q_OBJECT

public:
	OtlpMetricExporter(MetricsService* service, MetricsOptions options,
		QObject* parent = nullptr);

public slots:
	void start();
	void shutdown();
	void send();

private:
	QString metricsUrl() const;
	QNetworkReply* postSnapshot();

	MetricsService* service = nullptr;
	MetricsOptions options;
	QNetworkAccessManager* network = nullptr;
	QTimer* timer = nullptr;
	int consecutiveFailures = 0;
};
