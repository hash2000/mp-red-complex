#pragma once
#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <optional>

/// Сообщение авторитета (конверт v1): heartbeat, claim/ack, changed,
/// transfer и handback. Идёт по каналу control.
struct AuthorityMessage {
	QString type;
	QString service;
	QString leader;
	QString owner;
	QString candidate;
	QString voter;
	QString target;
	QString phase;
	QString reason;
	quint64 epoch = 0;
	quint64 revision = 0;
	bool accepted = false;
	QStringList members;
	QJsonObject descriptor;
	QJsonObject policy;
};

namespace AuthorityMessages {

QByteArray encodeHeartbeat(const QString& service, const QString& leader,
	quint64 epoch, quint64 revision, const QStringList& members);
QByteArray encodeClaim(const QString& service, const QString& candidate,
	quint64 epoch, const QStringList& members);
QByteArray encodeAck(const QString& service, const QString& voter,
	const QString& candidate, quint64 epoch, bool accepted,
	const QString& reason = {});
QByteArray encodeChanged(const QString& service, const QString& owner,
	const QString& leader, quint64 epoch, quint64 revision,
	const QString& reason = {});
QByteArray encodeTransfer(const QString& service, const QString& target,
	quint64 epoch, const QString& phase);
QByteArray encodeHandback(const QString& service, quint64 epoch);
QByteArray encodeStandbyApply(const QString& service,
	const QJsonObject& descriptor, const QJsonObject& policy);

std::optional<AuthorityMessage> decode(const QByteArray& payload,
	QString* error = nullptr);
std::optional<AuthorityMessage> fromDecoded(const QString& type,
	const QJsonObject& body, QString* error = nullptr);

} // namespace AuthorityMessages
