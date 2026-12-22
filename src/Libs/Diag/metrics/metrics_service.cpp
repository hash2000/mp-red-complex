#include "Libs/Diag/metrics/metrics_service.h"
#include "Libs/Diag/metrics/metric_series.h"
#include "Libs/Diag/metrics/otlp_exporter.h"

#include <QDateTime>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QThread>
#include <QUuid>

#include <algorithm>
#include <atomic>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#endif

namespace {

std::atomic<MetricsService*> gActiveService{ nullptr };

qint64 nowMs() {
	return QDateTime::currentMSecsSinceEpoch();
}

/// Рабочий набор процесса: он же память, которую видно в диспетчере задач.
double residentMemoryBytes() {
#ifdef Q_OS_WIN
	PROCESS_MEMORY_COUNTERS_EX counters{};
	if (GetProcessMemoryInfo(GetCurrentProcess(),
			reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters))) {
		return static_cast<double>(counters.WorkingSetSize);
	}
#endif
	return 0.0;
}

QString seriesKey(const QString& name, const QVariantMap& attributes) {
	QString key = name;

	for (auto it = attributes.cbegin(); it != attributes.cend(); it++) {
		key += QLatin1Char('\x1f');
		key += it.key();
		key += QLatin1Char('=');
		key += it.value().toString();
	}

	return key;
}

QString attributesKey(const QVariantMap& attributes) {
	QString key;
	for (auto it = attributes.cbegin(); it != attributes.cend(); it++) {
		key += it.key();
		key += QLatin1Char('=');
		key += it.value().toString();
		key += QLatin1Char(';');
	}
	return key;
}

} // namespace

class MetricsService::Private {
public:
	MetricsService* q = nullptr;

	mutable QMutex mutex;
	QHash<QString, std::shared_ptr<MetricSeries>> series;

	struct Provider {
		QString name;
		QString unit;
		QString description;
		std::function<double()> provider;
		qint64 startMs = 0;
	};
	QVector<Provider> providers;

	MetricsOptions options;
	bool running = false;
	qint64 startedMs = 0;
	QString instanceId;

	QThread* thread = nullptr;
	OtlpMetricExporter* exporter = nullptr;

	std::atomic<qint64> exportedBatches{ 0 };
	std::atomic<qint64> exportedPoints{ 0 };
	std::atomic<qint64> failedBatches{ 0 };

	mutable QMutex errorMutex;
	QString lastError;

	std::shared_ptr<MetricSeries> findOrCreate(const QString& name, const QString& unit,
		const QString& description, const QVariantMap& attributes, bool gauge,
		double initialValue);
};

std::shared_ptr<MetricSeries> MetricsService::Private::findOrCreate(const QString& name,
	const QString& unit, const QString& description, const QVariantMap& attributes,
	bool gauge, double initialValue) {
	QMutexLocker locker(&mutex);

	const auto key = seriesKey(name, attributes);
	const auto existing = series.constFind(key);
	if (existing != series.constEnd()) {
		return *existing;
	}

	auto created = std::make_shared<MetricSeries>();
	created->name = name;
	created->unit = unit;
	created->description = description;
	created->attributes = attributes;
	created->gauge = gauge;
	created->startMs = nowMs();
	created->intValue.store(gauge ? 0 : 0, std::memory_order_relaxed);
	created->doubleValue.store(initialValue, std::memory_order_relaxed);

	series.insert(key, created);
	return created;
}

MetricsService::MetricsService()
	: d(std::make_unique<Private>()) {
	d->q = this;
}

MetricsService::~MetricsService() {
	stop();
}

bool MetricsService::start(const MetricsOptions& options) {
	if (d->running) {
		return true;
	}

	d->options = options;
	if (d->options.intervalSeconds < 1) {
		d->options.intervalSeconds = 1;
	}
	if (d->options.intervalSeconds > 3600) {
		d->options.intervalSeconds = 3600;
	}

	d->startedMs = nowMs();
	d->instanceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
	d->running = true;

	const auto started = d->startedMs;
	d->providers.append({ QStringLiteral("redcomplex.process.uptime"),
		QStringLiteral("s"), QStringLiteral("Время работы процесса с запуска"),
		[started] { return static_cast<double>(nowMs() - started) / 1000.0; }, started });
	d->providers.append({ QStringLiteral("redcomplex.process.memory.rss"),
		QStringLiteral("By"), QStringLiteral("Резидентная память процесса"),
		[] { return residentMemoryBytes(); }, started });

	gActiveService.store(this, std::memory_order_release);

	if (!d->options.endpoint.trimmed().isEmpty()) {
		d->thread = new QThread();
		d->thread->setObjectName(QStringLiteral("metrics-exporter"));
		d->exporter = new OtlpMetricExporter(this, d->options);
		d->exporter->moveToThread(d->thread);
		QObject::connect(d->thread, &QThread::started,
			d->exporter, &OtlpMetricExporter::start);
		d->thread->start();

		qInfo().noquote() << "Metrics: OTLP export to" << d->options.endpoint
			<< "every" << d->options.intervalSeconds << "s";
	}
	else {
		qInfo() << "Metrics: OTLP endpoint is empty, registry only";
	}

	return true;
}

void MetricsService::stop() {
	if (!d->running) {
		return;
	}

	d->running = false;

	if (d->exporter && d->thread) {
		// Последняя отправка: экспортёр ждёт ответа с таймаутом.
		if (d->thread->isRunning()) {
			QMetaObject::invokeMethod(d->exporter, "shutdown",
				Qt::BlockingQueuedConnection);
		}

		d->thread->quit();
		d->thread->wait(5000);

		delete d->exporter;
		d->exporter = nullptr;

		delete d->thread;
		d->thread = nullptr;
	}

	MetricsService* expected = this;
	gActiveService.compare_exchange_strong(expected, nullptr,
		std::memory_order_acq_rel);
}

bool MetricsService::isRunning() const {
	return d->running;
}

MetricCounter MetricsService::counter(const QString& name, const QString& unit,
	const QString& description, const QVariantMap& attributes) {
	return MetricCounter(d->findOrCreate(name, unit, description, attributes, false, 0.0));
}

MetricGauge MetricsService::gauge(const QString& name, double initialValue,
	const QString& unit, const QString& description, const QVariantMap& attributes) {
	return MetricGauge(d->findOrCreate(name, unit, description, attributes, true,
		initialValue));
}

void MetricsService::setGauge(const QString& name, double value, const QString& unit,
	const QString& description, const QVariantMap& attributes) {
	gauge(name, value, unit, description, attributes).set(value);
}

void MetricsService::addCounter(const QString& name, qint64 delta, const QString& unit,
	const QString& description, const QVariantMap& attributes) {
	counter(name, unit, description, attributes).add(delta);
}

void MetricsService::addGaugeProvider(const QString& name, const QString& unit,
	const QString& description, std::function<double()> provider) {
	QMutexLocker locker(&d->mutex);
	d->providers.append({ name, unit, description, std::move(provider), nowMs() });
}

MetricSnapshot MetricsService::snapshot() const {
	MetricSnapshot result;
	result.timestampMs = nowMs();

	QVector<Private::Provider> providers;
	{
		QMutexLocker locker(&d->mutex);
		for (auto it = d->series.cbegin(); it != d->series.cend(); ++it) {
			const auto& series = it.value();
			MetricPoint point;
			point.name = series->name;
			point.unit = series->unit;
			point.description = series->description;
			point.isGauge = series->gauge;
			point.startMs = series->startMs;
			point.timeMs = result.timestampMs;
			point.attributes = series->attributes;
			point.intValue = series->intValue.load(std::memory_order_relaxed);
			point.doubleValue = series->doubleValue.load(std::memory_order_relaxed);
			result.points.append(point);
		}

		providers = d->providers;
	}

	for (const auto& provider : providers) {
		MetricPoint point;
		point.name = provider.name;
		point.unit = provider.unit;
		point.description = provider.description;
		point.isGauge = true;
		point.startMs = provider.startMs;
		point.timeMs = result.timestampMs;
		point.doubleValue = provider.provider ? provider.provider() : 0.0;
		result.points.append(point);
	}

	std::sort(result.points.begin(), result.points.end(),
		[](const MetricPoint& left, const MetricPoint& right) {
			if (left.name != right.name) {
				return left.name < right.name;
			}
			return attributesKey(left.attributes) < attributesKey(right.attributes);
		});

	return result;
}

bool MetricsService::isExporting() const {
	return d->running && !d->options.endpoint.trimmed().isEmpty();
}

QString MetricsService::endpoint() const {
	return d->options.endpoint;
}

int MetricsService::intervalSeconds() const {
	return d->options.intervalSeconds;
}

qint64 MetricsService::exportedBatches() const {
	return d->exportedBatches.load(std::memory_order_relaxed);
}

qint64 MetricsService::exportedPoints() const {
	return d->exportedPoints.load(std::memory_order_relaxed);
}

qint64 MetricsService::failedBatches() const {
	return d->failedBatches.load(std::memory_order_relaxed);
}

QString MetricsService::lastError() const {
	QMutexLocker locker(&d->errorMutex);
	return d->lastError;
}

QString MetricsService::serviceInstanceId() const {
	return d->instanceId;
}

void MetricsService::noteExportSuccess(int points) {
	d->exportedBatches.fetch_add(1, std::memory_order_relaxed);
	d->exportedPoints.fetch_add(points, std::memory_order_relaxed);

	QMutexLocker locker(&d->errorMutex);
	d->lastError.clear();
}

void MetricsService::noteExportFailure(const QString& error) {
	d->failedBatches.fetch_add(1, std::memory_order_relaxed);

	QMutexLocker locker(&d->errorMutex);
	d->lastError = error;
}

MetricsService* MetricsService::active() {
	return gActiveService.load(std::memory_order_acquire);
}
