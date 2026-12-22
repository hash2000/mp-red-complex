#include "Libs/Collab/access/access_messages.h"

#include <QJsonDocument>
#include <QJsonValue>

namespace {

constexpr int kProtocolVersion = 1;

QByteArray encodeObject(const QString& type, const QJsonObject& body) {
	QJsonObject object = body;
	object.insert(QStringLiteral("v"), kProtocolVersion);
	object.insert(QStringLiteral("type"), type);
	return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

bool checkEnvelope(const QJsonObject& body, const QString& expectedType,
	QString* error) {
	if (body.value(QStringLiteral("v")).toInt() != kProtocolVersion) {
		if (error) {
			*error = QStringLiteral("Неподдерживаемая версия сообщения прав.");
		}
		return false;
	}
	const QString type = body.value(QStringLiteral("type")).toString();
	if (type != expectedType) {
		if (error) {
			*error = QStringLiteral("Ожидалось сообщение прав %1, пришло %2.")
				.arg(expectedType, type);
		}
		return false;
	}
	return true;
}

bool readService(const QJsonObject& body, QString* serviceId, QString* error) {
	const QString service = body.value(QStringLiteral("service")).toString();
	if (service.trimmed().isEmpty()) {
		if (error) {
			*error = QStringLiteral("В сообщении прав не указан сервис.");
		}
		return false;
	}
	if (serviceId) {
		*serviceId = service;
	}
	return true;
}

} // namespace

QByteArray AccessMessages::encodeAccessEffective(const QString& serviceId,
	const EffectiveRights& rights) {
	QJsonObject body = rights.toJson();
	body.insert(QStringLiteral("service"), serviceId);
	return encodeObject(QStringLiteral("access-effective"), body);
}

QByteArray AccessMessages::encodeAccessUpdated(const QString& serviceId,
	const EffectiveRights& rights) {
	QJsonObject body = rights.toJson();
	body.insert(QStringLiteral("service"), serviceId);
	return encodeObject(QStringLiteral("access-updated"), body);
}

QByteArray AccessMessages::encodeAccessDenied(const AccessDenied& denied) {
	QJsonObject body;
	body.insert(QStringLiteral("service"), denied.service);
	body.insert(QStringLiteral("key"), denied.key);
	body.insert(QStringLiteral("scope"), denied.scope);
	body.insert(QStringLiteral("revision"),
		QJsonValue(static_cast<qint64>(denied.revision)));
	if (!denied.reason.isEmpty()) {
		body.insert(QStringLiteral("reason"), denied.reason);
	}
	return encodeObject(QStringLiteral("access-denied"), body);
}

std::optional<EffectiveRights> AccessMessages::decodeAccessEffective(
	const QJsonObject& body, QString* serviceId, QString* error) {
	if (!checkEnvelope(body, QStringLiteral("access-effective"), error)
		|| !readService(body, serviceId, error)) {
		return std::nullopt;
	}
	return EffectiveRights::fromJson(body, error);
}

std::optional<EffectiveRights> AccessMessages::decodeAccessUpdated(
	const QJsonObject& body, QString* serviceId, QString* error) {
	if (!checkEnvelope(body, QStringLiteral("access-updated"), error)
		|| !readService(body, serviceId, error)) {
		return std::nullopt;
	}
	return EffectiveRights::fromJson(body, error);
}

std::optional<AccessMessages::AccessDenied> AccessMessages::decodeAccessDenied(
	const QJsonObject& body, QString* error) {
	if (!checkEnvelope(body, QStringLiteral("access-denied"), error)) {
		return std::nullopt;
	}

	AccessDenied denied;
	denied.service = body.value(QStringLiteral("service")).toString();
	denied.key = body.value(QStringLiteral("key")).toString();
	denied.scope = body.value(QStringLiteral("scope")).toString();
	denied.reason = body.value(QStringLiteral("reason")).toString();
	const qint64 revision = body.value(QStringLiteral("revision")).toInteger(0);
	if (denied.service.trimmed().isEmpty() || denied.key.trimmed().isEmpty()) {
		if (error) {
			*error = QStringLiteral("В отказе прав нет сервиса или ключа.");
		}
		return std::nullopt;
	}
	if (revision < 0) {
		if (error) {
			*error = QStringLiteral("Ревизия отказа прав не может быть отрицательной.");
		}
		return std::nullopt;
	}
	denied.revision = static_cast<quint64>(revision);
	return denied;
}
