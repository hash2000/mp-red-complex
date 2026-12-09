#pragma once
#include "Libs/Diag/breadcrumbs/breadcrumb.h"
#include "Libs/Diag/util/circular_buffer.h"

#include <QJsonArray>
#include <QMutex>
#include <QVector>

/// Последние действия приложения. Кольцевой буфер фиксированной ёмкости:
/// старые события вытесняются, память не растёт.
class Breadcrumbs {
public:
	explicit Breadcrumbs(int capacity = 128);

	void add(const QString& category, const QString& message,
		const QVariantMap& data = {});

	QVector<Breadcrumb> items() const;
	QJsonArray toJson() const;

	void clear();
	int size() const;
	int capacity() const;

private:
	mutable QMutex mutex;
	CircularBuffer<Breadcrumb> buffer;
};
