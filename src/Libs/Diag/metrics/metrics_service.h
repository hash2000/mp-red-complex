#pragma once
#include "Libs/Diag/metrics/metric_types.h"

#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <functional>
#include <memory>

/// Параметры экспорта метрик.
struct MetricsOptions {
	/// Базовый адрес OTLP/HTTP, например http://127.0.0.1:4318.
	/// Пусто — метрики только собираются в реестре, без отправки.
	QString endpoint;
	/// Период отправки в секундах.
	int intervalSeconds = 15;
	QString serviceName;
	QString serviceVersion;
	/// Необязательный токен: уходит как `Authorization: Bearer`.
	QString token;
};

/// Реестр метрик и OTLP-экспортёр.
///
/// Счётчики монотонны и накапливаются с момента создания серии, измерения
/// отдают текущее значение. Отправка идёт в отдельном потоке, поэтому
/// зависший интерфейс не останавливает выгрузку.
class MetricsService {
public:
	MetricsService();
	~MetricsService();

	MetricsService(const MetricsService&) = delete;
	MetricsService& operator=(const MetricsService&) = delete;

	bool start(const MetricsOptions& options);
	void stop();
	bool isRunning() const;

	MetricCounter counter(const QString& name, const QString& unit = {},
		const QString& description = {}, const QVariantMap& attributes = {});
	MetricGauge gauge(const QString& name, double initialValue = 0.0,
		const QString& unit = {}, const QString& description = {},
		const QVariantMap& attributes = {});
	void setGauge(const QString& name, double value, const QString& unit = {},
		const QString& description = {}, const QVariantMap& attributes = {});
	void addCounter(const QString& name, qint64 delta = 1, const QString& unit = {},
		const QString& description = {}, const QVariantMap& attributes = {});

	/// Измерение, значение которого вычисляется в момент снимка.
	void addGaugeProvider(const QString& name, const QString& unit,
		const QString& description, std::function<double()> provider);

	MetricSnapshot snapshot() const;

	bool isExporting() const;
	QString endpoint() const;
	int intervalSeconds() const;
	qint64 exportedBatches() const;
	qint64 exportedPoints() const;
	qint64 failedBatches() const;
	QString lastError() const;
	QString serviceInstanceId() const;

	/// Вызывается экспортёром; не для прикладного кода.
	void noteExportSuccess(int points);
	void noteExportFailure(const QString& error);

	static MetricsService* active();

private:
	class Private;
	std::unique_ptr<Private> d;
};
