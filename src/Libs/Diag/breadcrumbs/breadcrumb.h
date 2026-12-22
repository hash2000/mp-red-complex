#pragma once
#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <QVariantMap>

/// Событие-«хлебная крошка»: что делало приложение перед проблемой.
/// В отличие от записи журнала это факт действия, а не текст сообщения.
struct Breadcrumb {
	QDateTime timestamp;
	QString category;
	QString message;
	QVariantMap data;
};

QJsonObject breadcrumbToJson(const Breadcrumb& breadcrumb);
