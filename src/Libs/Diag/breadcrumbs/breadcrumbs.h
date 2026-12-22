#pragma once
#include "Libs/Diag/breadcrumbs/breadcrumb.h"
#include "Libs/Diag/util/circular_buffer.h"

#include <QFile>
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

	/// Журнал на диске: каждое событие дописывается строкой JSON. Нужен,
	/// чтобы breadcrumbs пережили падение процесса и попали в архив.
	void enableJournal(const QString& path);
	void disableJournal();
	QString journalPath() const;

private:
	mutable QMutex mutex;
	CircularBuffer<Breadcrumb> buffer;
	QFile journal;
	QString journalFilePath;
};

