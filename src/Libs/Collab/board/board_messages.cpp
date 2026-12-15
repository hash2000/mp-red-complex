#include "Libs/Collab/board/board_messages.h"

#include <QJsonDocument>
#include <QJsonValue>

namespace {

constexpr int kProtocolVersion = 1;
constexpr auto kType = "board-state";

QByteArray encodeObject(const QString& type, const QJsonObject& body) {
	QJsonObject object = body;
	object.insert(QStringLiteral("v"), kProtocolVersion);
	object.insert(QStringLiteral("type"), type);
	return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

} // namespace

QByteArray BoardMessages::encodeState(const QString& service,
	const QString& document, quint64 revision, const QString& author,
	const QJsonObject& state) {
	QJsonObject body;
	body.insert(QStringLiteral("service"), service);
	body.insert(QStringLiteral("doc"), document);
	body.insert(QStringLiteral("revision"),
		QJsonValue(static_cast<qint64>(revision)));
	body.insert(QStringLiteral("author"), author);
	body.insert(QStringLiteral("state"), state);
	return encodeObject(QString::fromLatin1(kType), body);
}

std::optional<BoardStateMessage> BoardMessages::decode(const QByteArray& payload,
	QString* error) {
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(payload, &parseError);
	if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
		if (error) {
			*error = QStringLiteral("Состояние доски не является JSON-объектом.");
		}
		return std::nullopt;
	}
	const QJsonObject body = document.object();
	if (body.value(QStringLiteral("v")).toInt() != kProtocolVersion) {
		if (error) {
			*error = QStringLiteral("Неподдерживаемая версия состояния доски.");
		}
		return std::nullopt;
	}
	return fromDecoded(body.value(QStringLiteral("type")).toString(), body, error);
}

std::optional<BoardStateMessage> BoardMessages::fromDecoded(const QString& type,
	const QJsonObject& body, QString* error) {
	if (type != QString::fromLatin1(kType)) {
		if (error) {
			*error = QStringLiteral("Неизвестный тип сообщения доски: %1.").arg(type);
		}
		return std::nullopt;
	}
	BoardStateMessage message;
	message.service = body.value(QStringLiteral("service")).toString();
	message.document = body.value(QStringLiteral("doc")).toString();
	message.author = body.value(QStringLiteral("author")).toString();
	message.state = body.value(QStringLiteral("state")).toObject();
	const qint64 revision = body.value(QStringLiteral("revision")).toInteger(0);
	if (message.service.isEmpty() || message.document.isEmpty()
		|| revision < 0 || message.state.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Некорректное сообщение состояния доски.");
		}
		return std::nullopt;
	}
	message.revision = static_cast<quint64>(revision);
	return message;
}
