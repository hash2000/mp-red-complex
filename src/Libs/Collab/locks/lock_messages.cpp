#include "Libs/Collab/locks/lock_messages.h"

#include <QJsonDocument>
#include <QJsonValue>

namespace {

constexpr int kProtocolVersion = 1;

bool isLockType(const QString& type) {
	return type == QStringLiteral("lock-request")
		|| type == QStringLiteral("lock-granted")
		|| type == QStringLiteral("lock-denied")
		|| type == QStringLiteral("lock-released")
		|| type == QStringLiteral("lock-heartbeat")
		|| type == QStringLiteral("lock-steal");
}

QByteArray encodeObject(const QString& type, const QJsonObject& body) {
	QJsonObject object = body;
	object.insert(QStringLiteral("v"), kProtocolVersion);
	object.insert(QStringLiteral("type"), type);
	return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QJsonObject baseBody(const QString& service, const QString& document,
	const QString& item) {
	QJsonObject body;
	body.insert(QStringLiteral("service"), service);
	body.insert(QStringLiteral("doc"), document);
	body.insert(QStringLiteral("item"), item);
	return body;
}

} // namespace

QByteArray LockMessages::encodeRequest(const QString& service,
	const QString& document, const QString& item, quint64 seq) {
	QJsonObject body = baseBody(service, document, item);
	body.insert(QStringLiteral("seq"), QJsonValue(static_cast<qint64>(seq)));
	return encodeObject(QStringLiteral("lock-request"), body);
}

QByteArray LockMessages::encodeGranted(const QString& service,
	const QString& document, const QString& item, const QString& holder,
	quint64 seq, qint64 remainingMs) {
	QJsonObject body = baseBody(service, document, item);
	body.insert(QStringLiteral("holder"), holder);
	body.insert(QStringLiteral("seq"), QJsonValue(static_cast<qint64>(seq)));
	body.insert(QStringLiteral("remainingMs"), remainingMs);
	return encodeObject(QStringLiteral("lock-granted"), body);
}

QByteArray LockMessages::encodeDenied(const QString& service,
	const QString& document, const QString& item, const QString& holder,
	qint64 remainingMs, const QString& reason) {
	QJsonObject body = baseBody(service, document, item);
	body.insert(QStringLiteral("holder"), holder);
	body.insert(QStringLiteral("remainingMs"), remainingMs);
	if (!reason.isEmpty()) {
		body.insert(QStringLiteral("reason"), reason);
	}
	return encodeObject(QStringLiteral("lock-denied"), body);
}

QByteArray LockMessages::encodeReleased(const QString& service,
	const QString& document, const QString& item, const QString& holder) {
	QJsonObject body = baseBody(service, document, item);
	body.insert(QStringLiteral("holder"), holder);
	return encodeObject(QStringLiteral("lock-released"), body);
}

QByteArray LockMessages::encodeHeartbeat(const QString& service,
	const QString& document, const QString& item, const QString& holder,
	qint64 remainingMs) {
	QJsonObject body = baseBody(service, document, item);
	body.insert(QStringLiteral("holder"), holder);
	body.insert(QStringLiteral("remainingMs"), remainingMs);
	return encodeObject(QStringLiteral("lock-heartbeat"), body);
}

QByteArray LockMessages::encodeSteal(const QString& service,
	const QString& document, const QString& item, quint64 seq) {
	QJsonObject body = baseBody(service, document, item);
	body.insert(QStringLiteral("seq"), QJsonValue(static_cast<qint64>(seq)));
	return encodeObject(QStringLiteral("lock-steal"), body);
}

std::optional<LockMessage> LockMessages::decode(const QByteArray& payload,
	QString* error) {
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(payload, &parseError);
	if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
		if (error) {
			*error = QStringLiteral("Сообщение блокировки не является JSON-объектом.");
		}
		return std::nullopt;
	}
	const QJsonObject body = document.object();
	if (body.value(QStringLiteral("v")).toInt() != kProtocolVersion) {
		if (error) {
			*error = QStringLiteral("Неподдерживаемая версия сообщения блокировки.");
		}
		return std::nullopt;
	}
	return fromDecoded(body.value(QStringLiteral("type")).toString(), body, error);
}

std::optional<LockMessage> LockMessages::fromDecoded(const QString& type,
	const QJsonObject& body, QString* error) {
	if (!isLockType(type)) {
		if (error) {
			*error = QStringLiteral("Неизвестный тип сообщения блокировки: %1.")
				.arg(type);
		}
		return std::nullopt;
	}
	LockMessage message;
	message.type = type;
	message.service = body.value(QStringLiteral("service")).toString();
	message.document = body.value(QStringLiteral("doc")).toString();
	message.item = body.value(QStringLiteral("item")).toString();
	message.holder = body.value(QStringLiteral("holder")).toString();
	message.reason = body.value(QStringLiteral("reason")).toString();
	if (message.service.isEmpty() || message.document.isEmpty()
		|| message.item.isEmpty()) {
		if (error) {
			*error = QStringLiteral("В сообщении блокировки нет сервиса, документа или объекта.");
		}
		return std::nullopt;
	}
	const qint64 seq = body.value(QStringLiteral("seq")).toInteger(0);
	const qint64 remaining = body.value(QStringLiteral("remainingMs")).toInteger(0);
	if (seq < 0 || remaining < 0) {
		if (error) {
			*error = QStringLiteral("Отрицательный seq или остаток аренды.");
		}
		return std::nullopt;
	}
	message.seq = static_cast<quint64>(seq);
	message.remainingMs = remaining;
	return message;
}
