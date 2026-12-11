#include "Content/UsersModule/services/users_registry_service.h"
#include "Content/UsersModule/data_providers/users_registry/i_users_registry_data_provider.h"
#include "Content/UsersModule/extensions/crypto_extensions.h"

#include "Libs/Base/crypto/bip_39.h"
#include "Libs/Identity/identity.h"
#include "Libs/Resources/resources.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QString>

#include <vector>

#include <sodium.h>

class UsersRegistryService::Private {
public:
	Private(UsersRegistryService* parent) : q(parent) {}
	UsersRegistryService* q;

	IUsersRegistryDataProvider* usersRegistryDataProvider;
	Resources* resources;
	QString lastError;

	static bool saveEncryptedSeed(const QDir& profilePath, const QString& userHash, const QByteArray& salt, const QByteArray& encryptedSeed);
	static bool saveIdentityCard(const QDir& profilePath, const IdentityCard& card);
};

UsersRegistryService::UsersRegistryService(
	Resources* resources,
	IUsersRegistryDataProvider* usersRegistryDataProvider)
	: QObject(nullptr)
	, d(std::make_unique<Private>(this)) {
	d->usersRegistryDataProvider = usersRegistryDataProvider;
	d->resources = resources;
}

UsersRegistryService::~UsersRegistryService() = default;

QString UsersRegistryService::lastError() const {
	return d->lastError;
}

bool UsersRegistryService::registerUser(const QString& username, const QString& password,
	QStringList& outSeedPhrase, const QString& displayName) {
	using namespace Extensions::Users::Crypto;

	d->lastError.clear();
	try {
		const QString existingHash = d->usersRegistryDataProvider->getUserHashByUsername(username);
		if (!existingHash.isEmpty()) {
			throw std::runtime_error("Username already taken.");
		}

		if (password.isEmpty()) {
			throw std::runtime_error("Password is empty.");
		}

		Bip39 bip39(d->resources);

		// 1. Генерируем seed-фразу
		outSeedPhrase = bip39.generateMnemonic(128);

		// 2. Получаем мастер - сид
		QByteArray masterSeed = bip39.mnemonicToSeed(outSeedPhrase);

		// 3. Выводим идентичность и user_hash. Идентичность детерминирована
		// seed-фразой: её можно восстановить на любой машине без сервера.
		QString identityError;
		auto identity = Identity::fromMasterSeed(masterSeed, &identityError);
		if (!identity) {
			sodium_memzero(masterSeed.data(), masterSeed.size());
			throw std::runtime_error(identityError.toStdString());
		}
		const QString userHash = identity->userHash;

		auto profile_path = d->resources->createProfilePath(userHash, false);
		if (!profile_path) {
			identity->wipe();
			sodium_memzero(masterSeed.data(), masterSeed.size());
			throw std::runtime_error("Can't create user profile path.");
		}

		// 4. Шифруем и сохраняем seed-фразу
		std::vector<uint8_t> salt(crypto_pwhash_SALTBYTES);
		randombytes_buf(salt.data(), salt.size());
		QByteArray saltBA = QByteArray::fromRawData(reinterpret_cast<const char*>(salt.data()), salt.size());

		QByteArray encKey = deriveEncryptionKey(password, saltBA);
		QString seedPhraseStr = outSeedPhrase.join(' ');
		QByteArray encryptedSeed = encryptSeedPhrase(seedPhraseStr, encKey);

		if (!Private::saveEncryptedSeed(profile_path.value().absolutePath(), userHash, saltBA, encryptedSeed)) {
			identity->wipe();
			sodium_memzero(masterSeed.data(), masterSeed.size());
			sodium_memzero(encKey.data(), encKey.size());
			throw std::runtime_error("Can't save user secrets.");
		}

		// 5. Публичная карточка: только открытые ключи и подпись, без секретов.
		Private::saveIdentityCard(profile_path.value(),
			Identity::createCard(*identity, username));

		// 6. Добавляем в accounts.db (локальный реестр этой машины)
		if (!d->usersRegistryDataProvider->addUser(userHash, username)) {
			identity->wipe();
			sodium_memzero(masterSeed.data(), masterSeed.size());
			sodium_memzero(encKey.data(), encKey.size());
			throw std::runtime_error("Can't add user to registry.");
		}

		// 7. Очищаем
		identity->wipe();
		sodium_memzero(masterSeed.data(), masterSeed.size());
		sodium_memzero(encKey.data(), encKey.size());
	}
	catch (const std::exception& e) {
		d->lastError = QString::fromUtf8(e.what());
		qCritical() << "Registration failed:" << e.what();
		return false;
	}

	return true;
}

bool UsersRegistryService::restoreFromSeed(const QStringList& seedPhrase,
	const QString& newPassword, const QString& username) {
	using namespace Extensions::Users::Crypto;

	d->lastError.clear();
	try {
		if (newPassword.isEmpty()) {
			throw std::runtime_error("Password is empty.");
		}

		Bip39 bip39(d->resources);

		// 1. Валидируем seed-фразу и получаем мастер-сид
		QByteArray masterSeed = bip39.mnemonicToSeed(seedPhrase);

		// 2. Выводим идентичность: она должна совпасть с прежней
		QString identityError;
		auto identity = Identity::fromMasterSeed(masterSeed, &identityError);
		if (!identity) {
			sodium_memzero(masterSeed.data(), masterSeed.size());
			throw std::runtime_error(identityError.toStdString());
		}
		const QString userHash = identity->userHash;

		auto profile_path = d->resources->createProfilePath(userHash, false);
		if (!profile_path) {
			identity->wipe();
			sodium_memzero(masterSeed.data(), masterSeed.size());
			throw std::runtime_error("Can't create user profile path.");
		}

		// 3. Генерируем новую соль
		std::vector<uint8_t> salt(crypto_pwhash_SALTBYTES);
		randombytes_buf(salt.data(), salt.size());
		QByteArray saltBA = QByteArray::fromRawData(reinterpret_cast<const char*>(salt.data()), salt.size());

		// 4. Выводим ключ шифрования из нового пароля
		QByteArray encKey = deriveEncryptionKey(newPassword, saltBA);

		// 5. Шифруем seed-фразу
		QString seedPhraseStr = seedPhrase.join(' ');
		QByteArray encryptedSeed = encryptSeedPhrase(seedPhraseStr, encKey);

		// 6. Сохраняем (перезаписываем auth.enc)
		if (!Private::saveEncryptedSeed(profile_path.value().absolutePath(), userHash, saltBA, encryptedSeed)) {
			identity->wipe();
			sodium_memzero(masterSeed.data(), masterSeed.size());
			sodium_memzero(encKey.data(), encKey.size());
			throw std::runtime_error("Failed to save auth file");
		}

		// 7. Восстанавливаем публичную карточку (те же ключи, новая подпись)
		Private::saveIdentityCard(profile_path.value(),
			Identity::createCard(*identity,
				username.isEmpty() ? userHash : username));

		// 8. Локальный реестр: без записи username → hash вход по имени
		// невозможен, поэтому на новой машине имя обязательно.
		if (!username.isEmpty()) {
			const auto existing = d->usersRegistryDataProvider->getUserHashByUsername(username);
			if (!existing.isEmpty() && existing != userHash) {
				identity->wipe();
				sodium_memzero(masterSeed.data(), masterSeed.size());
				sodium_memzero(encKey.data(), encKey.size());
				throw std::runtime_error("Username belongs to another identity.");
			}
			if (existing.isEmpty()
				&& !d->usersRegistryDataProvider->addUser(userHash, username)) {
				identity->wipe();
				sodium_memzero(masterSeed.data(), masterSeed.size());
				sodium_memzero(encKey.data(), encKey.size());
				throw std::runtime_error("Can't add restored user to registry.");
			}
		}

		// 9. Очищаем
		identity->wipe();
		sodium_memzero(masterSeed.data(), masterSeed.size());
		sodium_memzero(encKey.data(), encKey.size());

		qDebug() << "User restored successfully from seed. Hash:" << userHash;
	}
	catch (const std::exception& e) {
		d->lastError = QString::fromUtf8(e.what());
		qCritical() << "Restore failed:" << e.what();
		return false;
	}

	return true;
}

bool UsersRegistryService::Private::saveEncryptedSeed(
	const QDir& profilePath,
	const QString& userHash,
	const QByteArray& salt,
	const QByteArray& encryptedSeed) {
	QFile file(profilePath.filePath("auth.enc"));
	if (!file.open(QIODevice::WriteOnly)) {
		return false;
	}

	// Формат файла: [salt (16 байт)] [encrypted_seed]
	file.write(salt);
	file.write(encryptedSeed);
	file.close();

	return true;
}
bool UsersRegistryService::Private::saveIdentityCard(const QDir& profilePath,
	const IdentityCard& card) {
	QFile file(profilePath.filePath(QStringLiteral("identity.json")));
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		return false;
	}

	file.write(QJsonDocument(card.toJson()).toJson(QJsonDocument::Indented));
	return true;
}
