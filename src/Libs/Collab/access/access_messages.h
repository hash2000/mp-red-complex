#pragma once
#include "Libs/Collab/access/access_policy.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <optional>

/// Сообщения прав доступа (JSON, версия 1): access-effective, access-updated,
/// access-denied. Конверт общий с CollabMessages: { "v": 1, "type": … }.
namespace AccessMessages {

struct AccessDenied {
	QString service;
	QString key;
	QString scope;
	quint64 revision = 0;
	QString reason;
};

QByteArray encodeAccessEffective(const QString& serviceId,
	const EffectiveRights& rights);
QByteArray encodeAccessUpdated(const QString& serviceId,
	const EffectiveRights& rights);
QByteArray encodeAccessDenied(const AccessDenied& denied);

std::optional<EffectiveRights> decodeAccessEffective(const QJsonObject& body,
	QString* serviceId = nullptr, QString* error = nullptr);
std::optional<EffectiveRights> decodeAccessUpdated(const QJsonObject& body,
	QString* serviceId = nullptr, QString* error = nullptr);
std::optional<AccessDenied> decodeAccessDenied(const QJsonObject& body,
	QString* error = nullptr);

} // namespace AccessMessages
