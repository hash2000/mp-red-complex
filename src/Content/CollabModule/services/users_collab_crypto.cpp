#include "Content/CollabModule/services/users_collab_crypto.h"
#include "Content/UsersModule/services/users_service.h"

UsersCollabCrypto::UsersCollabCrypto(UsersService* users)
	: users(users) {
}

QByteArray UsersCollabCrypto::seal(const QByteArray& recipientBoxPublicKey,
	const QByteArray& plaintext) const {
	return users ? users->sealMessage(recipientBoxPublicKey, plaintext)
		: QByteArray();
}

std::optional<QByteArray> UsersCollabCrypto::open(
	const QByteArray& senderBoxPublicKey, const QByteArray& sealed) const {
	return users ? users->openMessage(senderBoxPublicKey, sealed) : std::nullopt;
}

