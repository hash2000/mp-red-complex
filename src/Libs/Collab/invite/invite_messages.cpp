#include "Libs/Collab/invite/invite_messages.h"

#include <QJsonDocument>

namespace {

constexpr int kVersion = 1;

QByteArray encode(const QString& type, const QJsonObject& body) {
	QJsonObject object = body;
	object.insert(QStringLiteral("v"), kVersion);
	object.insert(QStringLiteral("type"), type);
	return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

} // namespace

QByteArray InviteMessages::encodeRedeem(const QString& serviceId,
	const QString& token) {
	return encode(QStringLiteral("invite-redeem"), QJsonObject{
		{ QStringLiteral("service"), serviceId },
		{ QStringLiteral("token"), token },
	});
}

QByteArray InviteMessages::encodeAccepted(const QString& serviceId,
	const QString& role) {
	return encode(QStringLiteral("invite-accepted"), QJsonObject{
		{ QStringLiteral("service"), serviceId },
		{ QStringLiteral("role"), role },
	});
}

QByteArray InviteMessages::encodeDenied(const QString& serviceId,
	const QString& reason) {
	return encode(QStringLiteral("invite-denied"), QJsonObject{
		{ QStringLiteral("service"), serviceId },
		{ QStringLiteral("reason"), reason },
	});
}

std::optional<InviteMessages::Redeem> InviteMessages::decodeRedeem(
	const QJsonObject& body, QString* error) {
	Redeem redeem;
	redeem.serviceId = body.value(QStringLiteral("service")).toString();
	redeem.token = body.value(QStringLiteral("token")).toString();
	if (redeem.token.isEmpty()) {
		if (error) {
			*error = QStringLiteral("В запросе приглашения нет токена.");
		}
		return std::nullopt;
	}
	return redeem;
}

std::optional<InviteMessages::Accepted> InviteMessages::decodeAccepted(
	const QJsonObject& body, QString* error) {
	Accepted accepted;
	accepted.serviceId = body.value(QStringLiteral("service")).toString();
	accepted.role = body.value(QStringLiteral("role")).toString();
	if (accepted.serviceId.isEmpty()) {
		if (error) {
			*error = QStringLiteral("В ответе приглашения нет сервиса.");
		}
		return std::nullopt;
	}
	return accepted;
}

QString InviteMessages::decodeDeniedReason(const QJsonObject& body) {
	return body.value(QStringLiteral("reason")).toString();
}
