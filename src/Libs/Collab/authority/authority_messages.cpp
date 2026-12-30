#include "Libs/Collab/authority/authority_messages.h"
#include "Libs/Collab/authority/authority_util.h"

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
		|| type == QStringLiteral("standby-apply")
		|| type == QStringLiteral("standby-offer")
		|| type == QStringLiteral("standby-response");
}

void appendRawField(QByteArray& out, const QByteArray& value) {
	out.append(QByteArray::number(value.size()));
	out.append(':');
	out.append(value);
	out.append(';');
}

void appendField(QByteArray& out, const QString& value) {
	appendRawField(out, value.toUtf8());
}

QStringList sortedMembers(const QStringList& members) {
	QStringList result;
	for (const QString& member : members) {
		const QString key = AuthorityIds::peerKey(member);
		if (!key.isEmpty() && !result.contains(key)) {
			result.append(key);
		}
	}
	result.sort();
	return result;
}

} // namespace

QByteArray AuthorityMessages::encode(const AuthorityMessage& message) {
	QJsonObject body;
	body.insert(QStringLiteral("v"), kProtocolVersion);
	body.insert(QStringLiteral("type"), message.type);
	body.insert(QStringLiteral("service"), message.service);
	if (!message.leader.isEmpty()) {
		body.insert(QStringLiteral("leader"), message.leader);
	}
	if (!message.owner.isEmpty()) {
		body.insert(QStringLiteral("owner"), message.owner);
	}
	if (!message.candidate.isEmpty()) {
		body.insert(QStringLiteral("candidate"), message.candidate);
	}
	if (!message.voter.isEmpty()) {
		body.insert(QStringLiteral("voter"), message.voter);
	}
	if (!message.target.isEmpty()) {
		body.insert(QStringLiteral("target"), message.target);
	}
	if (!message.phase.isEmpty()) {
		body.insert(QStringLiteral("phase"), message.phase);
	}
	if (!message.reason.isEmpty()) {
		body.insert(QStringLiteral("reason"), message.reason);
	}
	if (!message.mode.isEmpty()) {
		body.insert(QStringLiteral("mode"), message.mode);
	}
	if (!message.signature.isEmpty()) {
		body.insert(QStringLiteral("signature"), message.signature);
	}
	if (!message.termNonce.isEmpty()) {
		body.insert(QStringLiteral("termNonce"), message.termNonce);
	}
	if (!message.endpoint.isEmpty()) {
		body.insert(QStringLiteral("endpoint"), message.endpoint);
	}
	body.insert(QStringLiteral("epoch"), QJsonValue(static_cast<qint64>(message.epoch)));
	if (message.targetEpoch != 0) {
		body.insert(QStringLiteral("targetEpoch"), QJsonValue(static_cast<qint64>(message.targetEpoch)));
	}
	body.insert(QStringLiteral("revision"), QJsonValue(static_cast<qint64>(message.revision)));
	if (message.type == QLatin1String("authority-ack")
		|| message.type == QLatin1String("authority-transfer")
		|| message.type == QLatin1String("authority-handback")
		|| message.type == QLatin1String("standby-response")) {
		body.insert(QStringLiteral("accepted"), message.accepted);
	}
	if (message.type == QLatin1String("authority-heartbeat")
		|| message.type == QLatin1String("authority-claim")) {
		body.insert(QStringLiteral("members"), QJsonArray::fromStringList(sortedMembers(message.members)));
	}
	if (!message.endpoints.isEmpty()) {
		body.insert(QStringLiteral("endpoints"), message.endpoints);
	}
	if (!message.descriptor.isEmpty()) {
		body.insert(QStringLiteral("descriptor"), message.descriptor);
	}
	if (!message.policy.isEmpty()) {
		body.insert(QStringLiteral("policy"), message.policy);
	}
	if (!message.memberSubjects.isEmpty()) {
		body.insert(QStringLiteral("memberSubjects"), QJsonArray::fromStringList(message.memberSubjects));
	}
	return QJsonDocument(body).toJson(QJsonDocument::Compact);
}

QByteArray AuthorityMessages::signatureTranscript(const AuthorityMessage& message) {
	QByteArray out = QByteArrayLiteral("redcomplex-collab-authority-v1");
	appendField(out, message.type);
	appendField(out, message.service);
	if (message.type == QLatin1String("authority-claim")) {
		appendField(out, QString::number(message.epoch));
		appendField(out, AuthorityIds::peerKey(message.candidate));
		appendField(out, message.termNonce.trimmed());
		appendField(out, sortedMembers(message.members).join(QStringLiteral(",")));
	}
	else if (message.type == QLatin1String("authority-ack")) {
		appendField(out, QString::number(message.epoch));
		appendField(out, AuthorityIds::peerKey(message.candidate));
		appendField(out, message.termNonce.trimmed());
		appendField(out, message.accepted ? QStringLiteral("1") : QStringLiteral("0"));
		appendField(out, AuthorityIds::peerKey(message.voter));
	}
	else if (message.type == QLatin1String("authority-changed")) {
		appendField(out, QString::number(message.epoch));
		appendField(out, message.owner);
		appendField(out, AuthorityIds::peerKey(message.leader));
		appendField(out, message.endpoint);
		appendField(out, message.reason);
		appendField(out, message.termNonce.trimmed());
	}
	else if (message.type == QLatin1String("authority-transfer")) {
		appendField(out, message.target);
		appendField(out, QString::number(message.epoch));
		appendField(out, QString::number(message.targetEpoch));
		appendField(out, message.phase);
		appendField(out, message.accepted ? QStringLiteral("1") : QStringLiteral("0"));
		appendField(out, message.owner);
	}
	else if (message.type == QLatin1String("authority-handback")) {
		appendField(out, QString::number(message.epoch));
		appendField(out, message.target);
		appendField(out, message.accepted ? QStringLiteral("1") : QStringLiteral("0"));
		appendField(out, message.phase);
		appendField(out, message.reason);
		appendField(out, message.owner);
	}
	else if (message.type == QLatin1String("standby-apply")) {
		appendField(out, QString::number(message.epoch));
		appendRawField(out, QJsonDocument(message.descriptor).toJson(QJsonDocument::Compact));
		appendRawField(out, QJsonDocument(message.policy).toJson(QJsonDocument::Compact));
		QStringList subjects = message.memberSubjects;
		subjects.sort();
		appendField(out, subjects.join(QStringLiteral(",")));
	}
	else if (message.type == QLatin1String("authority-heartbeat")) {
		appendField(out, AuthorityIds::peerKey(message.leader));
		appendField(out, QString::number(message.epoch));
		appendField(out, QString::number(message.revision));
		appendField(out, sortedMembers(message.members).join(QStringLiteral(",")));
		appendRawField(out, QJsonDocument(message.endpoints).toJson(QJsonDocument::Compact));
	}
	else {
		appendField(out, message.mode);
		appendField(out, QString::number(message.epoch));
	}
	return out;
}

QByteArray AuthorityMessages::encodeHeartbeat(const QString& service,
	const QString& leader, quint64 epoch, quint64 revision,
	const QStringList& members, const QString& signature,
	const QJsonObject& endpoints) {
	AuthorityMessage message;
	message.type = QStringLiteral("authority-heartbeat");
	message.service = service;
	message.leader = leader;
	message.epoch = epoch;
	message.revision = revision;
	message.members = members;
	message.signature = signature;
	message.endpoints = endpoints;
	return encode(message);
}

QByteArray AuthorityMessages::encodeClaim(const QString& service,
	const QString& candidate, quint64 epoch, const QStringList& members,
	const QString& termNonce, const QString& signature) {
	AuthorityMessage message;
	message.type = QStringLiteral("authority-claim");
	message.service = service;
	message.candidate = candidate;
	message.epoch = epoch;
	message.members = members;
	message.termNonce = termNonce;
	message.signature = signature;
	return encode(message);
}

QByteArray AuthorityMessages::encodeAck(const QString& service,
	const QString& voter, const QString& candidate, quint64 epoch, bool accepted,
	const QString& reason, const QString& termNonce, const QString& signature) {
	AuthorityMessage message;
	message.type = QStringLiteral("authority-ack");
	message.service = service;
	message.voter = voter;
	message.candidate = candidate;
	message.epoch = epoch;
	message.accepted = accepted;
	message.reason = reason;
	message.termNonce = termNonce;
	message.signature = signature;
	return encode(message);
}

QByteArray AuthorityMessages::encodeChanged(const QString& service,
	const QString& owner, const QString& leader, quint64 epoch, quint64 revision,
	const QString& reason, const QString& signature, const QString& endpoint,
	const QString& termNonce) {
	AuthorityMessage message;
	message.type = QStringLiteral("authority-changed");
	message.service = service;
	message.owner = owner;
	message.leader = leader;
	message.epoch = epoch;
	message.revision = revision;
	message.reason = reason;
	message.signature = signature;
	message.endpoint = endpoint;
	message.termNonce = termNonce;
	return encode(message);
}

QByteArray AuthorityMessages::encodeTransfer(const QString& service,
	const QString& target, quint64 epoch, const QString& phase,
	const QString& signature, bool accepted, const QString& reason,
	quint64 targetEpoch) {
	AuthorityMessage message;
	message.type = QStringLiteral("authority-transfer");
	message.service = service;
	message.target = target;
	message.epoch = epoch;
	message.phase = phase;
	message.signature = signature;
	message.accepted = accepted;
	message.reason = reason;
	message.targetEpoch = targetEpoch;
	return encode(message);
}

QByteArray AuthorityMessages::encodeHandback(const QString& service,
	quint64 epoch, bool accepted, const QString& reason, const QString& phase,
	const QString& signature, const QString& target) {
	AuthorityMessage message;
	message.type = QStringLiteral("authority-handback");
	message.service = service;
	message.epoch = epoch;
	message.accepted = accepted;
	message.reason = reason;
	message.phase = phase;
	message.signature = signature;
	message.target = target;
	return encode(message);
}

QByteArray AuthorityMessages::encodeStandbyApply(const QString& service,
	const QJsonObject& descriptor, const QJsonObject& policy,
	const QString& signature, quint64 epoch,
	const QStringList& memberSubjects) {
	AuthorityMessage message;
	message.type = QStringLiteral("standby-apply");
	message.service = service;
	message.descriptor = descriptor;
	message.policy = policy;
	message.signature = signature;
	message.epoch = epoch;
	message.memberSubjects = memberSubjects;
	return encode(message);
}

QByteArray AuthorityMessages::encodeStandbyOffer(const QString& service,
	const QString& mode, quint64 epoch) {
	AuthorityMessage message;
	message.type = QStringLiteral("standby-offer");
	message.service = service;
	message.mode = mode;
	message.epoch = epoch;
	return encode(message);
}

QByteArray AuthorityMessages::encodeStandbyResponse(const QString& service,
	const QString& mode, quint64 epoch, bool accepted, const QString& reason) {
	AuthorityMessage message;
	message.type = QStringLiteral("standby-response");
	message.service = service;
	message.mode = mode;
	message.epoch = epoch;
	message.accepted = accepted;
	message.reason = reason;
	return encode(message);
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
			*error = QStringLiteral("Неизвестный тип сообщения авторитета: %1.").arg(type);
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
	message.mode = body.value(QStringLiteral("mode")).toString();
	message.signature = body.value(QStringLiteral("signature")).toString();
	message.termNonce = body.value(QStringLiteral("termNonce")).toString();
	message.endpoint = body.value(QStringLiteral("endpoint")).toString();
	const qint64 epoch = body.value(QStringLiteral("epoch")).toInteger(0);
	const qint64 targetEpoch = body.value(QStringLiteral("targetEpoch")).toInteger(0);
	const qint64 revision = body.value(QStringLiteral("revision")).toInteger(0);
	if (message.service.isEmpty() || epoch < 0 || targetEpoch < 0 || revision < 0) {
		if (error) {
			*error = QStringLiteral("Некорректное сообщение авторитета.");
		}
		return std::nullopt;
	}
	message.epoch = static_cast<quint64>(epoch);
	message.targetEpoch = static_cast<quint64>(targetEpoch);
	message.revision = static_cast<quint64>(revision);
	message.accepted = body.value(QStringLiteral("accepted")).toBool(false);
	message.endpoints = body.value(QStringLiteral("endpoints")).toObject();
	message.descriptor = body.value(QStringLiteral("descriptor")).toObject();
	message.policy = body.value(QStringLiteral("policy")).toObject();
	for (const auto& member : body.value(QStringLiteral("members")).toArray()) {
		message.members.append(member.toString());
	}
	for (const auto& subject : body.value(QStringLiteral("memberSubjects")).toArray()) {
		if (!subject.toString().isEmpty()) {
			message.memberSubjects.append(subject.toString());
		}
	}
	return message;
}
