#pragma once
#include <QString>
#include <QVariantMap>

#include <atomic>

/// Одна серия метрики: имя, набор атрибутов и текущее значение.
/// Серия живёт, пока на неё есть хотя бы одна ссылка, поэтому дескрипторы
/// счётчиков можно хранить дольше, чем сам сервис метрик.
struct MetricSeries {
	QString name;
	QString unit;
	QString description;
	QVariantMap attributes;
	bool gauge = false;
	std::atomic<qint64> intValue{ 0 };
	std::atomic<double> doubleValue{ 0.0 };
	qint64 startMs = 0;
};
