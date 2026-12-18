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
#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrent>

#include <sodium.h>

class UsersService::Private {
public:
	struct LoginSecrets {
		bool ok = false;
		QString error;
		QString userHash;
		QString username;
		QString displayName;
		QByteArray encryptedSeed;
		QByteArray masterSeed;
		QByteArray dbKey;
		IdentityKeys identity;
		QDir profilePath;
	};

	struct LoginInput {
		QString userHash;
		QDir profilePath;
		QByteArray salt;
		QByteArray encryptedSeed;
		AuthKdfParams params;
	};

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
	std::unique_ptr<QFutureWatcher<LoginSecrets>> loginWatcher;

	bool readLoginInput(const QString& username, LoginInput* out, QString* error);
	LoginSecrets deriveLogin(const LoginInput& input, const QString& password);
	void applyLogin(LoginSecrets& secrets);

	// Читаем зашифрованную seed-фразу из файла
	static bool loadEncryptedSeed(
		const QDir& profilePath,
		const QString& userHash,
		QByteArray& outSalt,
		QByteArray& outEncryptedSeed,
		AuthKdfParams& outParams);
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

bool UsersService::Private::readLoginInput(const QString& username,
	LoginInput* out, QString* error) {
	const QString userHash = usersRegistryDataProvider
		? usersRegistryDataProvider->getUserHashByUsername(username) : QString();
	if (userHash.isEmpty()) {
		*error = QStringLiteral("Пользователь не зарегистрирован.");
		return false;
	}
	auto profilePath = resources->createProfilePath(userHash, true);
	if (!profilePath) {
		*error = QStringLiteral("Не удалось открыть каталог профиля.");
		return false;
	}
	LoginInput input;
	input.userHash = userHash;
	input.profilePath = *profilePath;
	if (!loadEncryptedSeed(*profilePath, userHash, input.salt,
		input.encryptedSeed, input.params)) {
		*error = QStringLiteral("Профиль не найден или auth.enc повреждён.");
		return false;
	}
	*out = input;
	return true;
}

UsersService::Private::LoginSecrets UsersService::Private::deriveLogin(
	const LoginInput& input, const QString& password) {
	using namespace Extensions::Users::Crypto;
	LoginSecrets secrets;
	secrets.userHash = input.userHash;
	secrets.profilePath = input.profilePath;
	secrets.encryptedSeed = input.encryptedSeed;
	try {
		QByteArray encKey = deriveEncryptionKey(password, input.salt,
			input.params);
		QString seedPhraseStr;
		try {
			seedPhraseStr = decryptSeedPhrase(input.encryptedSeed, encKey);
		}
		catch (const std::exception&) {
			sodium_memzero(encKey.data(), encKey.size());
			throw std::runtime_error("Invalid password");
		}
		const QStringList seedPhrase = seedPhraseStr.split(' ', Qt::SkipEmptyParts);
		Bip39 bip39(resources);
		QByteArray masterSeed = bip39.mnemonicToSeed(seedPhrase);
		if (computeUserHash(masterSeed) != input.userHash) {
			sodium_memzero(masterSeed.data(), masterSeed.size());
			sodium_memzero(encKey.data(), encKey.size());
			throw std::runtime_error("User hash mismatch (data corruption?)");
		}
		secrets.dbKey = deriveDatabaseKey(masterSeed);
		QString identityError;
		auto identity = Identity::fromMasterSeed(masterSeed, &identityError);
		if (!identity || identity->userHash != input.userHash) {
			if (identity) {
				identity->wipe();
			}
			sodium_memzero(masterSeed.data(), masterSeed.size());
			sodium_memzero(encKey.data(), encKey.size());
			sodium_memzero(secrets.dbKey.data(), secrets.dbKey.size());
			throw std::runtime_error(identityError.isEmpty()
				? "Identity hash mismatch (data corruption?)"
				: identityError.toStdString());
		}
		secrets.identity = *identity;
		identity->wipe();
		secrets.ok = true;
		sodium_memzero(masterSeed.data(), masterSeed.size());
		sodium_memzero(encKey.data(), encKey.size());
	}
	catch (const std::exception& e) {
		secrets.ok = false;
		secrets.error = QString::fromUtf8(e.what());
	}
	return secrets;
}

void UsersService::Private::applyLogin(LoginSecrets& secrets) {
	QString displayName = secrets.username;
	QFile cardFile(secrets.profilePath.filePath(QStringLiteral("identity.json")));
	if (cardFile.open(QIODevice::ReadOnly)) {
		const auto card = IdentityCard::fromJson(
			QJsonDocument::fromJson(cardFile.readAll()).object());
		QString cardError;
		if (card && card->userHash == secrets.userHash
			&& Identity::verifyCard(*card, &cardError)
			&& !card->displayName.trimmed().isEmpty()) {
			displayName = card->displayName.trimmed();
		}
	}
	currentUserHash = secrets.userHash;
	currentUserName = secrets.username;
	currentDisplayName = displayName;
	identity = secrets.identity;
	hasIdentity = true;
	resources->loadProfile(secrets.userHash);
	databasesService->setEncryptionKey(secrets.dbKey);
	databasesService->reloadAliases();
	encryptedSeed = secrets.encryptedSeed;
	usersRegistryDataProvider->updateLastLogin(secrets.userHash);

	auto view = std::make_shared<UserView>();
	view->data = std::make_shared<UserData>();
	view->data->loginHash = secrets.userHash;
	view->data->displayName = displayName;
	currentUser = view;

	secrets.identity.wipe();
	sodium_memzero(secrets.dbKey.data(), secrets.dbKey.size());
	qDebug() << "User logged in successfully. Hash:" << secrets.userHash;
	emit q->loginSuccess(*view);
}

bool UsersService::login(const QString& username, const QString& password) {
	d->lastError.clear();
	if (isAuthenticated()) {
		logout();
	}
	Private::LoginInput input;
	QString error;
	if (!d->readLoginInput(username, &input, &error)) {
		d->lastError = error;
		return false;
	}
	auto secrets = d->deriveLogin(input, password);
	if (!secrets.ok) {
		d->lastError = secrets.error;
		return false;
	}
	secrets.username = username;
	d->applyLogin(secrets);
	return true;
}

void UsersService::loginAsync(const QString& username, const QString& password) {
	if (d->loginWatcher) {
		return;
	}
	d->lastError.clear();
	if (isAuthenticated()) {
		logout();
	}
	Private::LoginInput input;
	QString error;
	if (!d->readLoginInput(username, &input, &error)) {
		d->lastError = error;
		emit loginFinished(false, error);
		return;
	}
	d->loginWatcher = std::make_unique<QFutureWatcher<Private::LoginSecrets>>();
	connect(d->loginWatcher.get(), &QFutureWatcher<Private::LoginSecrets>::finished,
		this, [this, username] {
			auto secrets = d->loginWatcher->result();
			if (auto* watcher = d->loginWatcher.release()) {
				watcher->deleteLater();
			}
			if (!secrets.ok) {
				d->lastError = secrets.error;
				emit loginFinished(false, secrets.error);
				return;
			}
			secrets.username = username;
			d->applyLogin(secrets);
			emit loginFinished(true, QString());
		});
	d->loginWatcher->setFuture(QtConcurrent::run(
		[this, input, password] { return d->deriveLogin(input, password); }));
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
	QByteArray& outEncryptedSeed,
	AuthKdfParams& outParams) {

	const auto path = profilePath.filePath("auth.enc");
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return false;
	}

	QByteArray fileData = file.readAll();
	file.close();

	QString error;
	if (!Extensions::Users::Crypto::decodeAuthFile(fileData, &outSalt,
		&outEncryptedSeed, &outParams, &error)) {
		qWarning() << "auth.enc:" << error;
		return false;
	}

	return true;
}

QString UsersService::currentUserHash() {
	return d->currentUserHash;
}

QByteArray UsersService::currentUserEncryptedSeed() {
	return d->encryptedSeed;
}
