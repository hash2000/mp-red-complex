#include "Libs/Collab/authority/authority_messages.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>

namespace {

constexpr int kProtocolVersion = 1;

bool isAuthorityType(const QString& type) {
	return type == QStringLiteral("authority-heartbeat")
		|| type == QStringLiteral("authority-claim")
		|| type == QStringLiteral("authority-ack")
		|| type == QStringLiteral("authority-changed")
		|| type == QStringLiteral("authority-transfer")
		|| type == QStringLiteral("authority-handback")
		|| type == QStringLiteral("standby-apply");
}

QByteArray encodeObject(const QString& type, const QJsonObject& body) {
	QJsonObject object = body;
	object.insert(QStringLiteral("v"), kProtocolVersion);
	object.insert(QStringLiteral("type"), type);
	return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QJsonObject baseBody(const QString& service) {
	QJsonObject body;
	body.insert(QStringLiteral("service"), service);
	return body;
}

} // namespace

QByteArray AuthorityMessages::encodeHeartbeat(const QString& service,
	const QString& leader, quint64 epoch, quint64 revision,
	const QStringList& members) {
	QJsonObject body = baseBody(service);
	body.insert(QStringLiteral("leader"), leader);
	body.insert(QStringLiteral("epoch"), QJsonValue(static_cast<qint64>(epoch)));
	body.insert(QStringLiteral("revision"), QJsonValue(static_cast<qint64>(revision)));
	body.insert(QStringLiteral("members"), QJsonArray::fromStringList(members));
	return encodeObject(QStringLiteral("authority-heartbeat"), body);
}

QByteArray AuthorityMessages::encodeClaim(const QString& service,
	const QString& candidate, quint64 epoch, const QStringList& members) {
	QJsonObject body = baseBody(service);
	body.insert(QStringLiteral("candidate"), candidate);
	body.insert(QStringLiteral("epoch"), QJsonValue(static_cast<qint64>(epoch)));
	body.insert(QStringLiteral("members"), QJsonArray::fromStringList(members));
	return encodeObject(QStringLiteral("authority-claim"), body);
}

QByteArray AuthorityMessages::encodeAck(const QString& service,
	const QString& voter, const QString& candidate, quint64 epoch, bool accepted,
	const QString& reason) {
	QJsonObject body = baseBody(service);
	body.insert(QStringLiteral("voter"), voter);
	body.insert(QStringLiteral("candidate"), candidate);
	body.insert(QStringLiteral("epoch"), QJsonValue(static_cast<qint64>(epoch)));
	body.insert(QStringLiteral("accepted"), accepted);
	if (!reason.isEmpty()) {
		body.insert(QStringLiteral("reason"), reason);
	}
	return encodeObject(QStringLiteral("authority-ack"), body);
}

QByteArray AuthorityMessages::encodeChanged(const QString& service,
	const QString& owner, const QString& leader, quint64 epoch, quint64 revision,
	const QString& reason) {
	QJsonObject body = baseBody(service);
	body.insert(QStringLiteral("owner"), owner);
	body.insert(QStringLiteral("leader"), leader);
	body.insert(QStringLiteral("epoch"), QJsonValue(static_cast<qint64>(epoch)));
	body.insert(QStringLiteral("revision"), QJsonValue(static_cast<qint64>(revision)));
	if (!reason.isEmpty()) {
		body.insert(QStringLiteral("reason"), reason);
	}
	return encodeObject(QStringLiteral("authority-changed"), body);
}

QByteArray AuthorityMessages::encodeTransfer(const QString& service,
	const QString& target, quint64 epoch, const QString& phase) {
	QJsonObject body = baseBody(service);
	body.insert(QStringLiteral("target"), target);
	body.insert(QStringLiteral("epoch"), QJsonValue(static_cast<qint64>(epoch)));
	body.insert(QStringLiteral("phase"), phase);
	return encodeObject(QStringLiteral("authority-transfer"), body);
}

QByteArray AuthorityMessages::encodeHandback(const QString& service,
	quint64 epoch) {
	QJsonObject body = baseBody(service);
	body.insert(QStringLiteral("epoch"), QJsonValue(static_cast<qint64>(epoch)));
	return encodeObject(QStringLiteral("authority-handback"), body);
}

QByteArray AuthorityMessages::encodeStandbyApply(const QString& service,
	const QJsonObject& descriptor, const QJsonObject& policy) {
	QJsonObject body = baseBody(service);
	body.insert(QStringLiteral("descriptor"), descriptor);
	body.insert(QStringLiteral("policy"), policy);
	return encodeObject(QStringLiteral("standby-apply"), body);
}

std::optional<AuthorityMessage> AuthorityMessages::decode(const QByteArray& payload,
	QString* error) {
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(payload, &parseError);
	if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
		if (error) {
			*error = QStringLiteral("Сообщение авторитета не является JSON-объектом.");
		}
		return std::nullopt;
	}
	const QJsonObject body = document.object();
	if (body.value(QStringLiteral("v")).toInt() != kProtocolVersion) {
		if (error) {
			*error = QStringLiteral("Неподдерживаемая версия сообщения авторитета.");
		}
		return std::nullopt;
	}
	return fromDecoded(body.value(QStringLiteral("type")).toString(), body, error);
}

std::optional<AuthorityMessage> AuthorityMessages::fromDecoded(const QString& type,
	const QJsonObject& body, QString* error) {
	if (!isAuthorityType(type)) {
		if (error) {
			*error = QStringLiteral("Неизвестный тип сообщения авторитета: %1.")
				.arg(type);
		}
		return std::nullopt;
	}
	AuthorityMessage message;
	message.type = type;
	message.service = body.value(QStringLiteral("service")).toString();
	message.leader = body.value(QStringLiteral("leader")).toString();
	message.owner = body.value(QStringLiteral("owner")).toString();
	message.candidate = body.value(QStringLiteral("candidate")).toString();
	message.voter = body.value(QStringLiteral("voter")).toString();
	message.target = body.value(QStringLiteral("target")).toString();
	message.phase = body.value(QStringLiteral("phase")).toString();
	message.reason = body.value(QStringLiteral("reason")).toString();
	const qint64 epoch = body.value(QStringLiteral("epoch")).toInteger(0);
	const qint64 revision = body.value(QStringLiteral("revision")).toInteger(0);
	if (message.service.isEmpty() || epoch < 0 || revision < 0) {
		if (error) {
			*error = QStringLiteral("Некорректное сообщение авторитета.");
		}
		return std::nullopt;
	}
	message.epoch = static_cast<quint64>(epoch);
	message.revision = static_cast<quint64>(revision);
	message.accepted = body.value(QStringLiteral("accepted")).toBool(false);
	message.descriptor = body.value(QStringLiteral("descriptor")).toObject();
	message.policy = body.value(QStringLiteral("policy")).toObject();
	for (const auto& member : body.value(QStringLiteral("members")).toArray()) {
		message.members.append(member.toString());
	}
	return message;
}
