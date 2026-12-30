#pragma once
#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <optional>

/// Сообщение авторитета (конверт v1): heartbeat, claim/ack, changed,
/// transfer, handback, standby-offer/response/apply. Идёт по control-каналу.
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
	QString mode;
	QString signature;
	QString termNonce;
	QString endpoint;
	quint64 epoch = 0;
	quint64 targetEpoch = 0;
	quint64 revision = 0;
	bool accepted = false;
	QStringList members;
	QJsonObject endpoints;
	QJsonObject descriptor;
	QJsonObject policy;
	QStringList memberSubjects;
};

namespace AuthorityMessages {

QByteArray encode(const AuthorityMessage& message);
/// Канонический доменный транскрипт для подписи (без поля signature).
QByteArray signatureTranscript(const AuthorityMessage& message);

QByteArray encodeHeartbeat(const QString& service, const QString& leader,
	quint64 epoch, quint64 revision, const QStringList& members,
	const QString& signature = {}, const QJsonObject& endpoints = {});
QByteArray encodeClaim(const QString& service, const QString& candidate,
	quint64 epoch, const QStringList& members, const QString& termNonce = {},
	const QString& signature = {});
QByteArray encodeAck(const QString& service, const QString& voter,
	const QString& candidate, quint64 epoch, bool accepted,
	const QString& reason = {}, const QString& termNonce = {},
	const QString& signature = {});
QByteArray encodeChanged(const QString& service, const QString& owner,
	const QString& leader, quint64 epoch, quint64 revision,
	const QString& reason = {}, const QString& signature = {},
	const QString& endpoint = {}, const QString& termNonce = {});
QByteArray encodeTransfer(const QString& service, const QString& target,
	quint64 epoch, const QString& phase, const QString& signature = {},
	bool accepted = true, const QString& reason = {}, quint64 targetEpoch = 0);
QByteArray encodeHandback(const QString& service, quint64 epoch,
	bool accepted = true, const QString& reason = {},
	const QString& phase = {}, const QString& signature = {},
	const QString& target = {});
QByteArray encodeStandbyApply(const QString& service,
	const QJsonObject& descriptor, const QJsonObject& policy,
	const QString& signature = {}, quint64 epoch = 0,
	const QStringList& memberSubjects = {});
QByteArray encodeStandbyOffer(const QString& service, const QString& mode,
	quint64 epoch);
QByteArray encodeStandbyResponse(const QString& service, const QString& mode,
	quint64 epoch, bool accepted, const QString& reason = {});

std::optional<AuthorityMessage> decode(const QByteArray& payload,
	QString* error = nullptr);
std::optional<AuthorityMessage> fromDecoded(const QString& type,
	const QJsonObject& body, QString* error = nullptr);

} // namespace AuthorityMessages
