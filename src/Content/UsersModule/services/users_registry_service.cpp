#include "Content/UsersModule/services/users_registry_service.h"
#include "Content/UsersModule/data_providers/users_registry/i_users_registry_data_provider.h"
#include "Content/UsersModule/extensions/crypto_extensions.h"

#include "Libs/Base/crypto/bip_39.h"
#include "Libs/Identity/identity.h"
#include "Libs/Resources/resources.h"
#include "Libs/Engine/scripting/command_context.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFutureWatcher>
#include <QString>
#include <QtConcurrent/QtConcurrent>

#include <vector>

#include <sodium.h>

class UsersRegistryService::Private {
public:
	struct RegistrationInput {
		QString username;
		QString displayName;
		QString userHash;
		QDir profilePath;
		QStringList seedPhrase;
		QByteArray masterSeed;
		IdentityKeys identity;
		QByteArray salt;
		AuthKdfParams params;
	};

	struct RegistrationSecrets {
		bool ok = false;
		QString error;
		QByteArray encryptedSeed;
	};

	Private(UsersRegistryService* parent) : q(parent) {}
	UsersRegistryService* q;

	IUsersRegistryDataProvider* usersRegistryDataProvider;
	Resources* resources;
	std::shared_ptr<CommandContext> globalContext;
	QString lastError;
	std::unique_ptr<QFutureWatcher<RegistrationSecrets>> registerWatcher;

	bool prepareRegistration(const QString& username, const QString& password,
		const QString& displayName, const AuthKdfParams& requestedParams,
		RegistrationInput* out);
	RegistrationSecrets deriveRegistration(const RegistrationInput& input,
		const QString& password);
	bool applyRegistration(RegistrationInput& input,
		const RegistrationSecrets& secrets, QString* error);

	static bool saveEncryptedSeed(const QDir& profilePath, const QString& userHash,
		const QByteArray& salt, const QByteArray& encryptedSeed,
		const AuthKdfParams& params);
	static bool saveIdentityCard(const QDir& profilePath, const IdentityCard& card);
};

UsersRegistryService::UsersRegistryService(
	Resources* resources,
	IUsersRegistryDataProvider* usersRegistryDataProvider,
	std::shared_ptr<CommandContext> globalContext)
	: QObject(nullptr)
	, d(std::make_unique<Private>(this)) {
	d->usersRegistryDataProvider = usersRegistryDataProvider;
	d->resources = resources;
	d->globalContext = std::move(globalContext);
}

UsersRegistryService::~UsersRegistryService() = default;

QString UsersRegistryService::lastError() const {
	return d->lastError;
}

AuthKdfParams UsersRegistryService::defaultKdfParams() const {
	AuthKdfParams params = authKdfParams(AuthKdfPreset::Fast);
	if (!d->globalContext) {
		return params;
	}
	const quint32 ops = d->globalContext
		->variable(QStringLiteral("auth.kdf.opslimit"), params.opsLimit)
		.toUInt();
	const quint32 memMiB = d->globalContext
		->variable(QStringLiteral("auth.kdf.memlimit"),
			params.memLimit / (1024 * 1024))
		.toUInt();
	AuthKdfParams configured{ ops, memMiB * 1024 * 1024 };
	return configured.isValid() ? configured : params;
}

QVector<UserAccount> UsersRegistryService::accounts() const {
	QVector<UserAccount> result = d->usersRegistryDataProvider
		? d->usersRegistryDataProvider->listAccounts() : QVector<UserAccount>{};
	for (auto& account : result) {
		const auto profile = d->resources
			? d->resources->createProfilePath(account.userHash, true) : std::nullopt;
		if (!profile) {
			continue;
		}
		QFile cardFile(profile->filePath(QStringLiteral("identity.json")));
		if (!cardFile.open(QIODevice::ReadOnly)) {
			continue;
		}
		const auto card = IdentityCard::fromJson(
			QJsonDocument::fromJson(cardFile.readAll()).object());
		if (card && card->userHash == account.userHash
			&& !card->displayName.trimmed().isEmpty()) {
			account.displayName = card->displayName.trimmed();
		}
	}
	return result;
}

bool UsersRegistryService::deleteAccount(const QString& userHash, QString* error) {
	if (userHash.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Пустой идентификатор пользователя.");
		}
		return false;
	}
	if (d->usersRegistryDataProvider
		&& !d->usersRegistryDataProvider->removeUser(userHash)) {
		if (error) {
			*error = QStringLiteral("Не удалось удалить запись из реестра.");
		}
		return false;
	}
	const auto usersPath = d->resources
		? d->resources->Directories.get(QStringLiteral("path.users")) : std::nullopt;
	const auto profilesPath = d->resources
		? d->resources->Directories.get(QStringLiteral("path.profiles")) : std::nullopt;
	bool removed = true;
	if (usersPath) {
		removed = QDir(usersPath->filePath(userHash)).removeRecursively() && removed;
	}
	if (profilesPath) {
		removed = QDir(profilesPath->filePath(userHash)).removeRecursively() && removed;
	}
	if (!removed) {
		if (error) {
			*error = QStringLiteral("Запись удалена, но каталог профиля удалить не удалось.");
		}
		return false;
	}
	return true;
}

bool UsersRegistryService::Private::prepareRegistration(const QString& username,
	const QString& password, const QString& displayName,
	const AuthKdfParams& requestedParams, RegistrationInput* out) {
	if (password.isEmpty()) {
		lastError = QStringLiteral("Password is empty.");
		return false;
	}
	const QString existingHash = usersRegistryDataProvider
		? usersRegistryDataProvider->getUserHashByUsername(username) : QString();
	if (!existingHash.isEmpty()) {
		lastError = QStringLiteral("Username already taken.");
		return false;
	}
	Bip39 bip39(resources);
	RegistrationInput input;
	input.username = username;
	input.displayName = displayName.isEmpty() ? username : displayName;
	input.seedPhrase = bip39.generateMnemonic(128);
	input.masterSeed = bip39.mnemonicToSeed(input.seedPhrase);
	QString identityError;
	auto identity = Identity::fromMasterSeed(input.masterSeed, &identityError);
	if (!identity) {
		sodium_memzero(input.masterSeed.data(), input.masterSeed.size());
		lastError = identityError;
		return false;
	}
	input.userHash = identity->userHash;
	input.identity = *identity;
	identity->wipe();
	auto profilePath = resources->createProfilePath(input.userHash, false);
	if (!profilePath) {
		input.identity.wipe();
		sodium_memzero(input.masterSeed.data(), input.masterSeed.size());
		lastError = QStringLiteral("Can't create user profile path.");
		return false;
	}
	input.profilePath = *profilePath;
	input.params = requestedParams.isValid()
		? requestedParams : q->defaultKdfParams();
	input.salt = QByteArray(crypto_pwhash_SALTBYTES, '\0');
	randombytes_buf(input.salt.data(), input.salt.size());
	*out = input;
	return true;
}

UsersRegistryService::Private::RegistrationSecrets
UsersRegistryService::Private::deriveRegistration(const RegistrationInput& input,
	const QString& password) {
	using namespace Extensions::Users::Crypto;
	RegistrationSecrets secrets;
	try {
		QByteArray encKey = deriveEncryptionKey(password, input.salt,
			input.params);
		secrets.encryptedSeed = encryptSeedPhrase(
			input.seedPhrase.join(' '), encKey);
		sodium_memzero(encKey.data(), encKey.size());
		secrets.ok = true;
	}
	catch (const std::exception& e) {
		secrets.error = QString::fromUtf8(e.what());
	}
	return secrets;
}

bool UsersRegistryService::Private::applyRegistration(RegistrationInput& input,
	const RegistrationSecrets& secrets, QString* error) {
	if (!Private::saveEncryptedSeed(input.profilePath.absolutePath(),
		input.userHash, input.salt, secrets.encryptedSeed, input.params)) {
		*error = QStringLiteral("Can't save user secrets.");
		return false;
	}
	Private::saveIdentityCard(input.profilePath,
		Identity::createCard(input.identity, input.displayName));
	if (!usersRegistryDataProvider->addUser(input.userHash, input.username)) {
		*error = QStringLiteral("Can't add user to registry.");
		return false;
	}
	input.identity.wipe();
	sodium_memzero(input.masterSeed.data(), input.masterSeed.size());
	return true;
}

bool UsersRegistryService::registerUser(const QString& username, const QString& password,
	QStringList& outSeedPhrase, const QString& displayName,
	const AuthKdfParams& requestedParams) {
	d->lastError.clear();
	Private::RegistrationInput input;
	if (!d->prepareRegistration(username, password, displayName, requestedParams,
		&input)) {
		return false;
	}
	const auto secrets = d->deriveRegistration(input, password);
	if (!secrets.ok) {
		d->lastError = secrets.error;
		input.identity.wipe();
		sodium_memzero(input.masterSeed.data(), input.masterSeed.size());
		return false;
	}
	QString error;
	if (!d->applyRegistration(input, secrets, &error)) {
		d->lastError = error;
		input.identity.wipe();
		sodium_memzero(input.masterSeed.data(), input.masterSeed.size());
		return false;
	}
	outSeedPhrase = input.seedPhrase;
	return true;
}

void UsersRegistryService::registerUserAsync(const QString& username,
	const QString& password, const QString& displayName,
	const AuthKdfParams& requestedParams) {
	if (d->registerWatcher) {
		return;
	}
	d->lastError.clear();
	Private::RegistrationInput input;
	if (!d->prepareRegistration(username, password, displayName, requestedParams,
		&input)) {
		emit registrationFinished(false, d->lastError, {});
		return;
	}
	d->registerWatcher = std::make_unique<QFutureWatcher<
		Private::RegistrationSecrets>>();
	connect(d->registerWatcher.get(),
		&QFutureWatcher<Private::RegistrationSecrets>::finished, this,
		[this, input]() mutable {
			const auto secrets = d->registerWatcher->result();
			if (auto* watcher = d->registerWatcher.release()) {
				watcher->deleteLater();
			}
			if (!secrets.ok) {
				d->lastError = secrets.error;
				input.identity.wipe();
				sodium_memzero(input.masterSeed.data(), input.masterSeed.size());
				emit registrationFinished(false, secrets.error, {});
				return;
			}
			QString error;
			if (!d->applyRegistration(input, secrets, &error)) {
				d->lastError = error;
				input.identity.wipe();
				sodium_memzero(input.masterSeed.data(), input.masterSeed.size());
				emit registrationFinished(false, error, {});
				return;
			}
			emit registrationFinished(true, QString(), input.seedPhrase);
		});
	d->registerWatcher->setFuture(QtConcurrent::run(
		[this, input, password] { return d->deriveRegistration(input, password); }));
}

bool UsersRegistryService::restoreFromSeed(const QStringList& seedPhrase,
	const QString& newPassword, const QString& username,
	const AuthKdfParams& requestedParams) {
	using namespace Extensions::Users::Crypto;

	d->lastError.clear();
	try {
		const AuthKdfParams params = requestedParams.isValid()
			? requestedParams : defaultKdfParams();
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
		QByteArray encKey = deriveEncryptionKey(newPassword, saltBA, params);

		// 5. Шифруем seed-фразу
		QString seedPhraseStr = seedPhrase.join(' ');
		QByteArray encryptedSeed = encryptSeedPhrase(seedPhraseStr, encKey);

		// 6. Сохраняем (перезаписываем auth.enc)
		if (!Private::saveEncryptedSeed(profile_path.value().absolutePath(), userHash,
			saltBA, encryptedSeed, params)) {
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
	const QByteArray& encryptedSeed,
	const AuthKdfParams& params) {
	QFile file(profilePath.filePath("auth.enc"));
	if (!file.open(QIODevice::WriteOnly)) {
		return false;
	}

	// Формат файла: версия + параметры KDF + salt + encrypted_seed.
	file.write(Extensions::Users::Crypto::encodeAuthFile(salt, encryptedSeed,
		params));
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
