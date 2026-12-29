#pragma once
#include "Libs/Identity/identity.h"

#include <QByteArray>
#include <QString>

#include <optional>
#include <functional>

/// Полезная нагрузка подписанной приглашающей ссылки.
struct InvitePayload {
	quint16 version = 1;
	QString serviceId;
	QString role;
	QString jti;
	qint64 issuedAtMs = 0;
	qint64 expiresAtMs = 0;
	int maxUses = 1;

	QJsonObject toJson() const;
	static std::optional<InvitePayload> fromJson(const QJsonObject& object,
		QString* error = nullptr);
};

/// Разобранный токен: полезная нагрузка, карточка издателя и подпись.
struct InviteToken {
	InvitePayload payload;
	IdentityCard issuer;
	QByteArray signature;
};

/// Серверная запись выпущенного приглашения.
/// Токен хранится в зашифрованной SQLCipher-базе для повторного копирования;
/// у старых записей до миграции он пустой.
struct InviteRecord {
	QString jti;
	QString serviceId;
	QString role;
	QString issuer;
	qint64 issuedAtMs = 0;
	qint64 expiresAtMs = 0;
	int maxUses = 1;
	int uses = 0;
	bool revoked = false;
	QString token;
};

/// Факт одного погашенного использования приглашения.
struct InviteUse {
	QString jti;
	QString subject;
	qint64 usedAtMs = 0;
};

enum class InviteStatus {
	Active,
	Exhausted,
	Expired,
	Revoked,
};

/// Статус токена с детерминированным приоритетом: отзыв > исчерпание > срок.
InviteStatus inviteStatus(const InviteRecord& invite, qint64 nowMs);
QString inviteStatusName(InviteStatus status);
QString inviteStatusTitle(InviteStatus status);

/// Создаёт base64url-токен, подписанный ключом владельца/админа.
QByteArray createInviteToken(const InvitePayload& payload,
	const IdentityKeys& keys, const QString& displayName);
QByteArray createInviteToken(const InvitePayload& payload,
	const IdentityCard& issuer,
	const std::function<QByteArray(const QByteArray&)>& sign);

std::optional<InviteToken> parseInviteToken(const QByteArray& token,
	QString* error = nullptr);

/// Проверяет карточку, подпись, срок и базовую валидность роли.
bool verifyInviteToken(const InviteToken& token, qint64 nowMs,
	QString* error = nullptr);
