#pragma once
#include <QString>
#include <QVariantMap>
#include <QVector>

#include <memory>

struct MetricSeries;

/// Дескриптор счётчика. Копируется свободно, добавление значения потокобезопасно.
class MetricCounter {
public:
	MetricCounter() = default;

	void add(qint64 delta = 1);
	qint64 value() const;
	bool isValid() const;

private:
	friend class MetricsService;

	explicit MetricCounter(std::shared_ptr<MetricSeries> series);

	std::shared_ptr<MetricSeries> series;
};

/// Дескриптор измерения: значение можно менять в любой момент.
class MetricGauge {
public:
	MetricGauge() = default;

	void set(double value);
	double value() const;
	bool isValid() const;

private:
	friend class MetricsService;

	explicit MetricGauge(std::shared_ptr<MetricSeries> series);

	std::shared_ptr<MetricSeries> series;
};

/// Точка метрики в снимке реестра.
struct MetricPoint {
	QString name;
	QString unit;
	QString description;
	bool isGauge = false;
	qint64 startMs = 0;
	qint64 timeMs = 0;
	QVariantMap attributes;
	qint64 intValue = 0;
	double doubleValue = 0.0;
};

/// Снимок всех серий на момент экспорта.
struct MetricSnapshot {
	QVector<MetricPoint> points;
	qint64 timestampMs = 0;
};
