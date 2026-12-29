#include "Libs/Collab/invite/invite_token.h"
#include "Libs/Collab/access/service_role.h"

#include <QJsonDocument>
#include <QJsonObject>

namespace {

constexpr int kSignatureBytes = 64;

QByteArray payloadBytes(const InvitePayload& payload) {
	return QJsonDocument(payload.toJson()).toJson(QJsonDocument::Compact);
}

QString base64Url(const QByteArray& data) {
	return QString::fromLatin1(data.toBase64(
		QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QByteArray fromBase64Url(const QString& text) {
	return QByteArray::fromBase64(text.toLatin1(),
		QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

} // namespace

QJsonObject InvitePayload::toJson() const {
	return QJsonObject{
		{ QStringLiteral("v"), version },
		{ QStringLiteral("service"), serviceId },
		{ QStringLiteral("role"), role },
		{ QStringLiteral("jti"), jti },
		{ QStringLiteral("iat"), issuedAtMs },
		{ QStringLiteral("exp"), expiresAtMs },
		{ QStringLiteral("maxUses"), maxUses },
	};
}

std::optional<InvitePayload> InvitePayload::fromJson(const QJsonObject& object,
	QString* error) {
	InvitePayload payload;
	payload.version = static_cast<quint16>(object.value(QStringLiteral("v")).toInt());
	payload.serviceId = object.value(QStringLiteral("service")).toString();
	payload.role = object.value(QStringLiteral("role")).toString();
	payload.jti = object.value(QStringLiteral("jti")).toString();
	payload.issuedAtMs = object.value(QStringLiteral("iat")).toInteger();
	payload.expiresAtMs = object.value(QStringLiteral("exp")).toInteger();
	payload.maxUses = object.value(QStringLiteral("maxUses")).toInt(1);

	if (payload.version != 1 || payload.serviceId.isEmpty()
		|| payload.jti.isEmpty() || payload.issuedAtMs <= 0
		|| payload.expiresAtMs <= payload.issuedAtMs || payload.maxUses < 1) {
		if (error) {
			*error = QStringLiteral("Некорректное приглашение.");
		}
		return std::nullopt;
	}
	if (!serviceRoleFromName(payload.role)) {
		if (error) {
			*error = QStringLiteral("Неизвестная роль приглашения.");
		}
		return std::nullopt;
	}
	return payload;
}

QByteArray createInviteToken(const InvitePayload& payload,
	const IdentityKeys& keys, const QString& displayName) {
	const IdentityCard card = Identity::createCard(keys, displayName);
	return createInviteToken(payload, card, [&keys](const QByteArray& bytes) {
		return Identity::sign(keys, bytes);
	});
}

QByteArray createInviteToken(const InvitePayload& payload,
	const IdentityCard& issuer,
	const std::function<QByteArray(const QByteArray&)>& sign) {
	InviteToken token;
	token.payload = payload;
	token.issuer = issuer;
	token.signature = sign(payloadBytes(payload));
	if (token.signature.size() != kSignatureBytes) {
		return {};
	}
	QJsonObject object{
		{ QStringLiteral("payload"), payload.toJson() },
		{ QStringLiteral("card"), token.issuer.toJson() },
		{ QStringLiteral("signature"), base64Url(token.signature) },
	};
	return QJsonDocument(object).toJson(QJsonDocument::Compact).toBase64(
		QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

std::optional<InviteToken> parseInviteToken(const QByteArray& token,
	QString* error) {
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(
		fromBase64Url(QString::fromLatin1(token)), &parseError);
	if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
		if (error) {
			*error = QStringLiteral("Приглашение не является корректным токеном.");
		}
		return std::nullopt;
	}
	const QJsonObject object = document.object();
	const auto payload = InvitePayload::fromJson(
		object.value(QStringLiteral("payload")).toObject(), error);
	if (!payload) {
		return std::nullopt;
	}
	const auto card = IdentityCard::fromJson(
		object.value(QStringLiteral("card")).toObject(), error);
	if (!card) {
		return std::nullopt;
	}
	const QByteArray signature = fromBase64Url(
		object.value(QStringLiteral("signature")).toString());
	if (signature.size() != kSignatureBytes) {
		if (error) {
			*error = QStringLiteral("Некорректная подпись приглашения.");
		}
		return std::nullopt;
	}
	InviteToken result;
	result.payload = *payload;
	result.issuer = *card;
	result.signature = signature;
	return result;
}

bool verifyInviteToken(const InviteToken& token, qint64 nowMs, QString* error) {
	QString cardError;
	if (!Identity::verifyCard(token.issuer, &cardError)) {
		if (error) {
			*error = cardError;
		}
		return false;
	}
	if (!Identity::verify(token.issuer.signPublicKey,
		payloadBytes(token.payload), token.signature)) {
		if (error) {
			*error = QStringLiteral("Подпись приглашения неверна.");
		}
		return false;
	}
	if (nowMs > token.payload.expiresAtMs) {
		if (error) {
			*error = QStringLiteral("Срок приглашения истёк.");
		}
		return false;
	}
	if (token.payload.serviceId.isEmpty() || token.payload.jti.isEmpty()) {
		if (error) {
			*error = QStringLiteral("В приглашении нет сервиса или jti.");
		}
		return false;
	}
	return true;
}

InviteStatus inviteStatus(const InviteRecord& invite, qint64 nowMs) {
	if (invite.revoked) {
		return InviteStatus::Revoked;
	}
	if (invite.uses >= invite.maxUses) {
		return InviteStatus::Exhausted;
	}
	if (nowMs > invite.expiresAtMs) {
		return InviteStatus::Expired;
	}
	return InviteStatus::Active;
}

QString inviteStatusName(InviteStatus status) {
	switch (status) {
	case InviteStatus::Active:
		return QStringLiteral("active");
	case InviteStatus::Exhausted:
		return QStringLiteral("exhausted");
	case InviteStatus::Expired:
		return QStringLiteral("expired");
	case InviteStatus::Revoked:
		return QStringLiteral("revoked");
	}
	return QStringLiteral("active");
}

QString inviteStatusTitle(InviteStatus status) {
	switch (status) {
	case InviteStatus::Active:
		return QStringLiteral("Активно");
	case InviteStatus::Exhausted:
		return QStringLiteral("Исчерпано");
	case InviteStatus::Expired:
		return QStringLiteral("Истекло");
	case InviteStatus::Revoked:
		return QStringLiteral("Отозвано");
	}
	return QStringLiteral("Активно");
}
