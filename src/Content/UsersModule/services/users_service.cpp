#include "Content/UsersModule/services/users_service.h"
#include "Content/UsersModule/data_providers/users_registry/i_users_registry_data_provider.h"
#include "Content/UsersModule/models/user_view.h"
#include "Content/UsersModule/models/user.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Content/UsersModule/extensions/crypto_extensions.h"

#include "Libs/Base/crypto/bip_39.h"
#include "Libs/Resources/resources.h"

#include <QCryptographicHash>
#include <QByteArray>
#include <QFile>
#include <QJsonDocument>

#include <sodium.h>

class UsersService::Private {
public:
	Private(UsersService* parent) : q(parent) { }
	UsersService* q;

	IUsersRegistryDataProvider* usersRegistryDataProvider = nullptr;
	DatabasesService* databasesService = nullptr;
	Resources* resources;
	QString currentUserHash;
	QString currentUserName;
	QString currentDisplayName;
	QByteArray encryptedSeed;
	IdentityKeys identity;
	bool hasIdentity = false;
	std::shared_ptr<UserView> currentUser;
	QString lastError;

	// Читаем зашифрованную seed-фразу из файла
	static bool loadEncryptedSeed(
		const QDir& profilePath,
		const QString& userHash,
		QByteArray& outSalt,
		QByteArray& outEncryptedSeed);
};

UsersService::UsersService(
	Resources* resources,
	DatabasesService* databasesService,
	IUsersRegistryDataProvider* usersRegistryDataProvider,
	QObject* parent)
	: QObject(parent)
	, d(std::make_unique<Private>(this)) {
	d->resources = resources;
	d->usersRegistryDataProvider = usersRegistryDataProvider;
	d->databasesService = databasesService;
}

UsersService::~UsersService() = default;

bool UsersService::login(const QString& username, const QString& password) {
	using namespace Extensions::Users::Crypto;

	d->lastError.clear();
	if (isAuthenticated()) {
		logout();
	}

	try {
		const QString userHash = d->usersRegistryDataProvider->getUserHashByUsername(username);
		if (userHash.isEmpty()) {
			throw std::runtime_error("Username is not registered.");
		}

		auto profile_path = d->resources->createProfilePath(userHash, true);
		if (!profile_path) {
			throw std::runtime_error("Can't open user profile path.");
		}

		// 1. Читаем зашифрованную seed-фразу из файла
		QByteArray salt, encryptedSeed;
		if (!Private::loadEncryptedSeed(profile_path.value(), userHash, salt, encryptedSeed)) {
			throw std::runtime_error("User not found or auth file corrupted");
		}

		// 2. Выводим ключ шифрования из пароля
		QByteArray encKey = deriveEncryptionKey(password, salt);

		// 3. Расшифровываем seed-фразу
		QString seedPhraseStr;
		try {
			seedPhraseStr = decryptSeedPhrase(encryptedSeed, encKey);
		}
		catch (const std::exception& e) {
			sodium_memzero(encKey.data(), encKey.size());
			throw std::runtime_error("Invalid password");
		}

		// 4. Парсим seed-фразу
		QStringList seedPhrase = seedPhraseStr.split(' ', Qt::SkipEmptyParts);

		// 5. Получаем мастер-сид из seed-фразы
		Bip39 bip39(d->resources);
		QByteArray masterSeed = bip39.mnemonicToSeed(seedPhrase);

		// 6. Проверяем, что user_hash совпадает
		QString computedHash = computeUserHash(masterSeed);
		if (computedHash != userHash) {
			sodium_memzero(masterSeed.data(), masterSeed.size());
			sodium_memzero(encKey.data(), encKey.size());
			throw std::runtime_error("User hash mismatch (data corruption?)");
		}

		QByteArray dbKey;
		try {
			// 7. Выводим ключ для БД
			dbKey = deriveDatabaseKey(masterSeed);
		}
		catch (const std::exception& e) {
			sodium_memzero(masterSeed.data(), masterSeed.size());
			sodium_memzero(encKey.data(), encKey.size());
			throw std::runtime_error("Invalid master seed");
		}

		// 8. Выводим ключи идентичности: ими подписывается рукопожатие и
		// шифруются сообщения. Ключи детерминированы seed-фразой и не
		// передаются серверам.
		QString identityError;
		auto identity = Identity::fromMasterSeed(masterSeed, &identityError);
		if (!identity) {
			sodium_memzero(masterSeed.data(), masterSeed.size());
			sodium_memzero(encKey.data(), encKey.size());
			sodium_memzero(dbKey.data(), dbKey.size());
			throw std::runtime_error(identityError.toStdString());
		}
		if (identity->userHash != userHash) {
			identity->wipe();
			sodium_memzero(masterSeed.data(), masterSeed.size());
			sodium_memzero(encKey.data(), encKey.size());
			sodium_memzero(dbKey.data(), dbKey.size());
			throw std::runtime_error("Identity hash mismatch (data corruption?)");
		}

		// 9. Устанавливаем контекст пользователя. Отображаемое имя берём из
		// локальной карточки (никнейм), а не из логина.
		QString displayName = username;
		QFile cardFile(profile_path.value().filePath(QStringLiteral("identity.json")));
		if (cardFile.open(QIODevice::ReadOnly)) {
			const auto card = IdentityCard::fromJson(
				QJsonDocument::fromJson(cardFile.readAll()).object());
			QString cardError;
			if (card && card->userHash == userHash
				&& Identity::verifyCard(*card, &cardError)
				&& !card->displayName.trimmed().isEmpty()) {
				displayName = card->displayName.trimmed();
			}
		}
		d->currentUserHash = userHash;
		d->currentUserName = username;
		d->currentDisplayName = displayName;
		d->identity = *identity;
		d->hasIdentity = true;
		d->resources->loadProfile(userHash);
		d->databasesService->setEncryptionKey(dbKey);
		d->databasesService->reloadAliases();
		d->encryptedSeed = encryptedSeed;

		// 10. Отмечаем вход в локальном реестре (только на этой машине)
		d->usersRegistryDataProvider->updateLastLogin(userHash);

		auto view = std::make_shared<UserView>();
		view->data = std::make_shared<UserData>();
		view->data->loginHash = userHash;
		view->data->displayName = displayName;
		d->currentUser = view;

		// 11. Очищаем чувствительные данные
		identity->wipe();
		sodium_memzero(masterSeed.data(), masterSeed.size());
		sodium_memzero(encKey.data(), encKey.size());
		sodium_memzero(dbKey.data(), dbKey.size());

		qDebug() << "User logged in successfully. Hash:" << userHash;
		emit loginSuccess(*view);
	}
	catch (const std::exception& e) {
		d->lastError = QString::fromUtf8(e.what());
		qCritical() << "Login failed:" << e.what();
		return false;
	}

	return true;
}

void UsersService::logout() {
	if (d->hasIdentity) {
		d->identity.wipe();
		d->hasIdentity = false;
	}
	d->identity = IdentityKeys{};

	d->encryptedSeed.clear();
	d->currentUserHash.clear();
	d->currentUserName.clear();
	d->currentDisplayName.clear();
	d->currentUser.reset();
	d->lastError.clear();
	d->resources->loadProfile();
	d->databasesService->cleadEncryptionKey();
	d->databasesService->reloadAliases();

	emit loggedOut();
}

bool UsersService::isAuthenticated() const {
	return d->hasIdentity && !d->currentUserHash.isEmpty();
}

bool UsersService::hasIdentity() const {
	return d->hasIdentity && d->identity.isValid();
}

QString UsersService::currentUserName() const {
	return d->currentUserName;
}

QString UsersService::currentDisplayName() const {
	return d->currentDisplayName;
}

std::shared_ptr<UserView> UsersService::currentUser() const {
	return d->currentUser;
}

QString UsersService::currentUserPeerId() const {
	if (!hasIdentity()) {
		return {};
	}
	return Identity::peerId(d->identity.signPublicKey);
}

QStringList UsersService::registeredUsernames() const {
	if (!d->usersRegistryDataProvider) {
		return {};
	}
	return d->usersRegistryDataProvider->listUsernames();
}

QString UsersService::lastError() const {
	return d->lastError;
}

std::optional<IdentityCard> UsersService::identityCard() const {
	if (!hasIdentity()) {
		return std::nullopt;
	}

	return Identity::createCard(d->identity,
		d->currentDisplayName.isEmpty() ? d->currentUserHash : d->currentDisplayName);
}

QString UsersService::publicIdentityJson() const {
	const auto card = identityCard();
	if (!card) {
		return {};
	}

	return QString::fromUtf8(QJsonDocument(card->toJson()).toJson(QJsonDocument::Compact));
}

QByteArray UsersService::signMessage(const QByteArray& message) const {
	if (!hasIdentity()) {
		return {};
	}

	return Identity::sign(d->identity, message);
}

QByteArray UsersService::sealMessage(const QByteArray& recipientBoxPublicKey,
	const QByteArray& plaintext) const {
	if (!hasIdentity()) {
		return {};
	}

	return Identity::seal(d->identity, recipientBoxPublicKey, plaintext);
}

std::optional<QByteArray> UsersService::openMessage(
	const QByteArray& senderBoxPublicKey, const QByteArray& sealed) const {
	if (!hasIdentity()) {
		return std::nullopt;
	}

	return Identity::open(d->identity, senderBoxPublicKey, sealed);
}

// Читаем зашифрованную seed-фразу из файла
bool UsersService::Private::loadEncryptedSeed(
	const QDir& profilePath,
	const QString& userHash,
	QByteArray& outSalt,
	QByteArray& outEncryptedSeed) {

	const auto path = profilePath.filePath("auth.enc");
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return false;
	}

	QByteArray fileData = file.readAll();
	file.close();

	int saltSize = crypto_pwhash_SALTBYTES;
	if (fileData.size() < saltSize) {
		return false;
	}

	outSalt = fileData.left(saltSize);
	outEncryptedSeed = fileData.mid(saltSize);

	return true;
}

QString UsersService::currentUserHash() {
	return d->currentUserHash;
}

QByteArray UsersService::currentUserEncryptedSeed() {
	return d->encryptedSeed;
}
