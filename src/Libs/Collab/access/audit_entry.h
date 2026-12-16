#pragma once
#include <QJsonObject>
#include <QString>

/// Запись аудита изменений ролей и политики доступа.
struct AuditEntry {
	QString serviceId;
	QString actor;
	QString action;
	QString target;
	QString details;
	qint64 timestampMs = 0;

	QJsonObject toJson() const {
		return QJsonObject{
			{ QStringLiteral("service"), serviceId },
			{ QStringLiteral("actor"), actor },
			{ QStringLiteral("action"), action },
			{ QStringLiteral("target"), target },
			{ QStringLiteral("details"), details },
			{ QStringLiteral("timestampMs"), timestampMs },
		};
	}
};
