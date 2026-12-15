#pragma once
#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <optional>

/// Сообщения аренд блокировок (конверт v1): lock-request, lock-granted,
/// lock-denied, lock-released, lock-heartbeat. Идут по каналу документа
/// вместе с service/doc.
struct LockMessage {
	QString type;
	QString service;
	QString document;
	QString item;
	QString holder;
	quint64 seq = 0;
	qint64 remainingMs = 0;
	QString reason;
};

namespace LockMessages {

QByteArray encodeRequest(const QString& service, const QString& document,
	const QString& item, quint64 seq);
QByteArray encodeGranted(const QString& service, const QString& document,
	const QString& item, const QString& holder, quint64 seq, qint64 remainingMs);
QByteArray encodeDenied(const QString& service, const QString& document,
	const QString& item, const QString& holder, qint64 remainingMs,
	const QString& reason);
QByteArray encodeReleased(const QString& service, const QString& document,
	const QString& item, const QString& holder);
QByteArray encodeHeartbeat(const QString& service, const QString& document,
	const QString& item, const QString& holder, qint64 remainingMs);
QByteArray encodeSteal(const QString& service, const QString& document,
	const QString& item, quint64 seq);

std::optional<LockMessage> decode(const QByteArray& payload,
	QString* error = nullptr);
/// Разбор уже раскодированного конверта CollabMessages.
std::optional<LockMessage> fromDecoded(const QString& type,
	const QJsonObject& body, QString* error = nullptr);

} // namespace LockMessages
