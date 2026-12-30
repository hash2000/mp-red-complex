#pragma once

#include "Libs/Collab/e2e/collab_e2e.h"

#include <QPointer>

class UsersService;

/// Production-кодек поверх UsersService: ключи не покидают его pimpl.
class UsersCollabCrypto final : public ICollabCrypto {
public:
	explicit UsersCollabCrypto(UsersService* users);

	QByteArray seal(const QByteArray& recipientBoxPublicKey,
		const QByteArray& plaintext) const override;
	std::optional<QByteArray> open(const QByteArray& senderBoxPublicKey,
		const QByteArray& sealed) const override;

private:
	QPointer<UsersService> users;
};
