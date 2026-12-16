#pragma once
#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <optional>

namespace InviteMessages {

struct Redeem {
	QString serviceId;
	QString token;
};

struct Accepted {
	QString serviceId;
	QString role;
};

QByteArray encodeRedeem(const QString& serviceId, const QString& token);
QByteArray encodeAccepted(const QString& serviceId, const QString& role);
QByteArray encodeDenied(const QString& serviceId, const QString& reason);

std::optional<Redeem> decodeRedeem(const QJsonObject& body, QString* error = nullptr);
std::optional<Accepted> decodeAccepted(const QJsonObject& body,
	QString* error = nullptr);
QString decodeDeniedReason(const QJsonObject& body);

} // namespace InviteMessages
