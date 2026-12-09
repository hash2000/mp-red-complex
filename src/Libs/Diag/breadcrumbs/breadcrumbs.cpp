#include "Libs/Diag/breadcrumbs/breadcrumbs.h"

#include <QMutexLocker>
#include <QVariant>

QJsonObject breadcrumbToJson(const Breadcrumb& breadcrumb) {
	QJsonObject object;
	object.insert(QStringLiteral("ts"),
		breadcrumb.timestamp.toUTC().toString(Qt::ISODateWithMs));
	object.insert(QStringLiteral("category"), breadcrumb.category);
	object.insert(QStringLiteral("message"), breadcrumb.message);

	if (!breadcrumb.data.isEmpty()) {
		object.insert(QStringLiteral("data"),
			QJsonObject::fromVariantMap(breadcrumb.data));
	}

	return object;
}

Breadcrumbs::Breadcrumbs(int capacity)
	: buffer(capacity > 0 ? capacity : 1) {
}

void Breadcrumbs::add(const QString& category, const QString& message,
	const QVariantMap& data) {
	Breadcrumb breadcrumb;
	breadcrumb.timestamp = QDateTime::currentDateTimeUtc();
	breadcrumb.category = category;
	breadcrumb.message = message;
	breadcrumb.data = data;

	QMutexLocker locker(&mutex);
	buffer.push(breadcrumb);
}

QVector<Breadcrumb> Breadcrumbs::items() const {
	QMutexLocker locker(&mutex);
	return buffer.toVector();
}

QJsonArray Breadcrumbs::toJson() const {
	QJsonArray array;
	for (const auto& breadcrumb : items()) {
		array.append(breadcrumbToJson(breadcrumb));
	}
	return array;
}

void Breadcrumbs::clear() {
	QMutexLocker locker(&mutex);
	buffer.clear();
}

int Breadcrumbs::size() const {
	QMutexLocker locker(&mutex);
	return buffer.size();
}

int Breadcrumbs::capacity() const {
	QMutexLocker locker(&mutex);
	return buffer.capacity();
}
