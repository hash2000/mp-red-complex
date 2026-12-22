#pragma once
#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <optional>

/// Сообщение состояния доски: сервис, документ, ревизия, автор и JSON.
struct BoardStateMessage {
	QString service;
	QString document;
	quint64 revision = 0;
	QString author;
	QJsonObject state;
};

namespace BoardMessages {

QByteArray encodeState(const QString& service, const QString& document,
	quint64 revision, const QString& author, const QJsonObject& state);

std::optional<BoardStateMessage> decode(const QByteArray& payload,
	QString* error = nullptr);
std::optional<BoardStateMessage> fromDecoded(const QString& type,
	const QJsonObject& body, QString* error = nullptr);

} // namespace BoardMessages
