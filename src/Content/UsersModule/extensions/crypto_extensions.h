#pragma once
#include "Content/UsersModule/extensions/auth_kdf.h"

#include <QString>
#include <QByteArray>

namespace Extensions::Users::Crypto {
QString computeUserHash(const QByteArray& masterSeed);
QByteArray deriveEncryptionKey(const QString& password, const QByteArray& salt,
	const AuthKdfParams& params = {});
QByteArray encryptSeedPhrase(const QString& seedPhrase, const QByteArray& encKey);
QByteArray deriveDatabaseKey(const QByteArray& masterSeed);
QString decryptSeedPhrase(const QByteArray& encryptedData, const QByteArray& encKey);

/// Формат auth.enc: заголовок с версией и параметрами KDF + salt + nonce +
/// ciphertext. Заголовок нужен, чтобы менять параметры без потери профилей.
QByteArray encodeAuthFile(const QByteArray& salt, const QByteArray& encryptedSeed,
	const AuthKdfParams& params);
bool decodeAuthFile(const QByteArray& data, QByteArray* salt,
	QByteArray* encryptedSeed, AuthKdfParams* params, QString* error = nullptr);
}
