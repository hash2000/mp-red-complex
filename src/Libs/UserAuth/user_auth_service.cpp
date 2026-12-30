#include "Libs/UserAuth/user_auth_service.h"

#include "Libs/Base/crypto/bip_39.h"
#include "Libs/Resources/resources.h"
#include "Libs/UserAuth/crypto_extensions.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

#include <sodium.h>

#include <exception>
#include <utility>

namespace {

void setError(QString* error, const QString& message) {
  if (error) {
    *error = message;
  }
}

void wipeByteArray(QByteArray& bytes) {
  if (!bytes.isEmpty()) {
    sodium_memzero(bytes.data(), static_cast<size_t>(bytes.size()));
  }
  bytes.clear();
}

struct SecretsGuard {
  QByteArray* masterSeed = nullptr;
  QByteArray* encKey = nullptr;
  QByteArray* storeKey = nullptr;

  ~SecretsGuard() {
    if (masterSeed) {
      wipeByteArray(*masterSeed);
    }
    if (encKey) {
      wipeByteArray(*encKey);
    }
    if (storeKey) {
      wipeByteArray(*storeKey);
    }
  }
};

bool writeAuthFile(const QString& path, const QByteArray& data, QString* error) {
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()
    || !file.commit()) {
    setError(error, QStringLiteral("Не удалось сохранить файл профиля auth.enc."));
    return false;
  }
  const QFileDevice::Permissions permissions =
    QFileDevice::ReadOwner | QFileDevice::WriteOwner;
  QFile::setPermissions(path, permissions);
  return true;
}

bool writeCompactJsonFile(const QString& path, const QJsonDocument& doc,
  const QString& failMessage, QString* error) {
  QSaveFile file(path);
  const QByteArray data = doc.toJson(QJsonDocument::Compact);
  if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()
    || !file.commit()) {
    setError(error, failMessage);
    return false;
  }
  return true;
}

} // namespace

bool UserAuthSession::isValid() const {
  return !userHash.isEmpty() && keys.isValid() && keys.userHash == userHash
    && storeKey.size() == 32;
}

class UserAuthService::Private {
public:
  QString rootDir;
  QString wordlistSourcePath;
  Resources resources;
  std::shared_ptr<UserAuthSession> session;

  QString usersDirPath() const {
    return QDir::cleanPath(rootDir + QStringLiteral("/users"));
  }

  QString accountsFilePath() const {
    return usersDirPath() + QStringLiteral("/accounts.json");
  }

  QString profileDirPath(const QString& userHash) const {
    return usersDirPath() + QLatin1Char('/') + userHash;
  }

  QString authFilePath(const QString& userHash) const {
    return profileDirPath(userHash) + QStringLiteral("/auth.enc");
  }

  QString cardFilePath(const QString& userHash) const {
    return profileDirPath(userHash) + QStringLiteral("/identity.json");
  }

  bool loadAccounts(QList<UserAccountInfo>* out, QString* error) const {
    out->clear();
    const QString path = accountsFilePath();
    if (!QFile::exists(path)) {
      return true;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
      setError(error, QStringLiteral("Не удалось прочитать реестр пользователей."));
      return false;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (doc.isNull() || !doc.isArray()) {
      setError(error, QStringLiteral("Реестр пользователей повреждён."));
      return false;
    }
    const QJsonArray array = doc.array();
    for (const QJsonValue& value : array) {
      if (!value.isObject()) {
        continue;
      }
      const QJsonObject obj = value.toObject();
      UserAccountInfo info;
      info.userHash = obj.value(QStringLiteral("userHash")).toString();
      info.username = obj.value(QStringLiteral("username")).toString();
      info.displayName = obj.value(QStringLiteral("displayName")).toString();
      info.createdAtMs = static_cast<qint64>(
        obj.value(QStringLiteral("createdAtMs")).toDouble());
      info.lastLoginMs = static_cast<qint64>(
        obj.value(QStringLiteral("lastLoginMs")).toDouble());
      if (!info.userHash.isEmpty() && !info.username.isEmpty()) {
        out->append(info);
      }
    }
    return true;
  }

  bool saveAccounts(const QList<UserAccountInfo>& accounts, QString* error) const {
    if (!QDir().mkpath(usersDirPath())) {
      setError(error, QStringLiteral("Не удалось создать каталог users."));
      return false;
    }
    QJsonArray array;
    for (const UserAccountInfo& info : accounts) {
      QJsonObject obj;
      obj.insert(QStringLiteral("userHash"), info.userHash);
      obj.insert(QStringLiteral("username"), info.username);
      obj.insert(QStringLiteral("displayName"), info.displayName);
      obj.insert(QStringLiteral("createdAtMs"),
        static_cast<double>(info.createdAtMs));
      obj.insert(QStringLiteral("lastLoginMs"),
        static_cast<double>(info.lastLoginMs));
      array.append(obj);
    }
    return writeCompactJsonFile(accountsFilePath(), QJsonDocument(array),
      QStringLiteral("Не удалось записать реестр пользователей."), error);
  }

  static bool usernameTaken(const QList<UserAccountInfo>& accounts,
    const QString& username) {
    const QString trimmed = username.trimmed();
    for (const UserAccountInfo& info : accounts) {
      if (info.username.compare(trimmed, Qt::CaseInsensitive) == 0) {
        return true;
      }
    }
    return false;
  }

  static std::optional<int> findAccountIndex(
    const QList<UserAccountInfo>& accounts, const QString& loginName) {
    const QString trimmed = loginName.trimmed();
    for (int i = 0; i < accounts.size(); ++i) {
      if (accounts.at(i).username.compare(trimmed, Qt::CaseInsensitive) == 0) {
        return i;
      }
    }
    for (int i = 0; i < accounts.size(); ++i) {
      if (!accounts.at(i).userHash.isEmpty() && accounts.at(i).userHash == trimmed) {
        return i;
      }
    }
    return std::nullopt;
  }

  void rollbackProfileFiles(const QString& userHash) {
    QFile::remove(authFilePath(userHash));
    QFile::remove(cardFilePath(userHash));
    QDir(usersDirPath()).rmdir(userHash);
  }

  bool writeProfile(const QString& userHash, const QByteArray& authData,
    const IdentityCard& card, QString* error) {
    const QString dirPath = profileDirPath(userHash);
    if (!QDir().mkpath(dirPath)) {
      setError(error, QStringLiteral("Не удалось создать каталог профиля пользователя."));
      return false;
    }
    if (!writeAuthFile(authFilePath(userHash), authData, error)) {
      rollbackProfileFiles(userHash);
      return false;
    }
    const QJsonDocument cardDoc(card.toJson());
    if (!writeCompactJsonFile(cardFilePath(userHash), cardDoc,
      QStringLiteral("Не удалось сохранить карточку пользователя identity.json."),
      error)) {
      rollbackProfileFiles(userHash);
      return false;
    }
    return true;
  }

  void clearSession() {
    if (session) {
      session->keys.wipe();
      wipeByteArray(session->storeKey);
      session->card.signature.clear();
      session.reset();
    }
  }
};

UserAuthService::UserAuthService(const QString& rootDir,
  const QString& wordlistSourcePath, QObject* parent)
  : QObject(parent)
  , d(std::make_unique<Private>()) {
  d->rootDir = QDir::cleanPath(rootDir);
  d->wordlistSourcePath = wordlistSourcePath;
  QDir().mkpath(d->usersDirPath());
  d->resources.Directories.set(QStringLiteral("path.users"), QDir(d->usersDirPath()));
  d->resources.Directories.set(QStringLiteral("path.auth.words"),
    QDir(d->rootDir + QStringLiteral("/bip39_wordlist.txt")));
}

UserAuthService::~UserAuthService() {
  logout();
}

QString UserAuthService::defaultRootDir() {
  const QString overrideDir =
    qEnvironmentVariable("REDCOMPLEX_CHAT_DATA_DIR").trimmed();
  if (!overrideDir.isEmpty()) {
    return QDir::cleanPath(overrideDir);
  }
  return QDir::cleanPath(
    QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation));
}

QString UserAuthService::rootDir() const {
  return d->rootDir;
}

bool UserAuthService::ensureWordlist(QString* error) {
  const QString targetPath = d->rootDir + QStringLiteral("/bip39_wordlist.txt");
  QDir().mkpath(d->rootDir);
  d->resources.Directories.set(QStringLiteral("path.users"), QDir(d->usersDirPath()));
  QDir().mkpath(d->usersDirPath());

  const QFileInfo existing(targetPath);
  if (existing.exists() && existing.isFile() && existing.size() > 0) {
    d->resources.Directories.set(QStringLiteral("path.auth.words"),
      QDir(targetPath));
    return true;
  }

  QString sourcePath;
  if (!d->wordlistSourcePath.isEmpty()
    && QFileInfo::exists(d->wordlistSourcePath)
    && QFileInfo(d->wordlistSourcePath).isFile()) {
    sourcePath = d->wordlistSourcePath;
  }
  if (sourcePath.isEmpty()) {
    const QString resourcePath = QStringLiteral(":/userauth/bip39/english.txt");
    if (QFile::exists(resourcePath)) {
      sourcePath = resourcePath;
    }
  }
  if (sourcePath.isEmpty()) {
    const QStringList starts = {
      QCoreApplication::applicationDirPath(),
      QDir::current().absolutePath()
    };
    for (const QString& start : starts) {
      QDir dir(start);
      for (int level = 0; level < 6; ++level) {
        const QString candidates[] = {
          dir.absoluteFilePath(
            QStringLiteral("src/Configurations/data/recovery/english.txt")),
          dir.absoluteFilePath(
            QStringLiteral("Configurations/data/recovery/english.txt"))
        };
        for (const QString& candidate : candidates) {
          const QFileInfo info(candidate);
          if (info.exists() && info.isFile()) {
            sourcePath = candidate;
            break;
          }
        }
        if (!sourcePath.isEmpty() || !dir.cdUp()) {
          break;
        }
      }
      if (!sourcePath.isEmpty()) {
        break;
      }
    }
  }

  if (sourcePath.isEmpty()) {
    setError(error, QStringLiteral(
      "Не найден словарь BIP39 (english.txt). Укажите путь к файлу словаря."));
    return false;
  }

  QFile source(sourcePath);
  if (!source.open(QIODevice::ReadOnly)) {
    setError(error, QStringLiteral("Не удалось прочитать файл словаря BIP39."));
    return false;
  }
  const QByteArray data = source.readAll();
  if (data.isEmpty()) {
    setError(error, QStringLiteral("Файл словаря BIP39 пуст."));
    return false;
  }
  QSaveFile out(targetPath);
  if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size()
    || !out.commit()) {
    setError(error, QStringLiteral("Не удалось сохранить словарь BIP39 в профиль."));
    return false;
  }
  QFile::setPermissions(targetPath,
    QFileDevice::ReadOwner | QFileDevice::WriteOwner);
  d->resources.Directories.set(QStringLiteral("path.auth.words"),
    QDir(targetPath));
  return true;
}

bool UserAuthService::registerUser(const QString& username,
  const QString& password, QStringList* outSeedPhrase,
  const QString& displayName, AuthKdfParams params, QString* error) {
  logout();
  const QString trimmedUsername = username.trimmed();
  if (trimmedUsername.isEmpty()) {
    setError(error, QStringLiteral("Имя пользователя не может быть пустым."));
    return false;
  }
  if (password.isEmpty()) {
    setError(error, QStringLiteral("Пароль не может быть пустым."));
    return false;
  }
  if (!params.isValid()) {
    params = authKdfParams(AuthKdfPreset::Fast);
  }
  if (!ensureWordlist(error)) {
    return false;
  }

  QList<UserAccountInfo> accounts;
  if (!d->loadAccounts(&accounts, error)) {
    return false;
  }
  if (Private::usernameTaken(accounts, trimmedUsername)) {
    setError(error, QStringLiteral("Пользователь с таким именем уже зарегистрирован."));
    return false;
  }

  QByteArray masterSeed;
  QByteArray encKey;
  QByteArray storeKey;
  SecretsGuard guard{ &masterSeed, &encKey, &storeKey };

  QStringList words;
  QString phrase;
  IdentityKeys keys;
  try {
    Bip39 bip39(&d->resources);
    words = bip39.generateMnemonic(128);
    phrase = words.join(QLatin1Char(' '));
    masterSeed = bip39.mnemonicToSeed(words);

    using namespace Extensions::Users::Crypto;
    const QString userHash = computeUserHash(masterSeed);
    if (Private::usernameTaken(accounts, trimmedUsername)
      || QFile::exists(d->authFilePath(userHash))) {
      setError(error, QStringLiteral("Такой профиль уже зарегистрирован."));
      return false;
    }

    QString keyError;
    const auto derivedKeys = Identity::fromMasterSeed(masterSeed, &keyError);
    if (!derivedKeys) {
      setError(error, QStringLiteral("Не удалось вывести ключи идентичности: %1")
        .arg(keyError));
      return false;
    }
    keys = *derivedKeys;

    const QString trimmedDisplay = displayName.trimmed().isEmpty()
      ? trimmedUsername : displayName.trimmed();
    const IdentityCard card = Identity::createCard(keys, trimmedDisplay);

    QByteArray salt(crypto_pwhash_SALTBYTES, Qt::Uninitialized);
    randombytes_buf(salt.data(), static_cast<size_t>(salt.size()));
    encKey = deriveEncryptionKey(password, salt, params);
    const QByteArray encryptedSeed = encryptSeedPhrase(phrase, encKey);
    const QByteArray authData = encodeAuthFile(salt, encryptedSeed, params);
    storeKey = deriveDatabaseKey(masterSeed);

    if (!d->writeProfile(userHash, authData, card, error)) {
      return false;
    }

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    UserAccountInfo info;
    info.userHash = userHash;
    info.username = trimmedUsername;
    info.displayName = trimmedDisplay;
    info.createdAtMs = now;
    info.lastLoginMs = now;
    accounts.append(info);
    if (!d->saveAccounts(accounts, error)) {
      d->rollbackProfileFiles(userHash);
      return false;
    }

    auto newSession = std::make_shared<UserAuthSession>();
    newSession->userHash = userHash;
    newSession->username = trimmedUsername;
    newSession->displayName = trimmedDisplay;
    newSession->keys = keys;
    newSession->card = card;
    newSession->storeKey = storeKey;
    newSession->profileDir = QDir(d->profileDirPath(userHash));
    d->session = newSession;
  }
  catch (const std::exception&) {
    qWarning() << "UserAuthService: ошибка регистрации нового пользователя";
    setError(error, QStringLiteral("Не удалось зарегистрировать пользователя."));
    return false;
  }

  keys.wipe();
  phrase.fill(QChar(0));
  phrase.clear();
  if (outSeedPhrase) {
    *outSeedPhrase = words;
  }
  const QString sessionUserHash = d->session->userHash;
  emit loggedIn(sessionUserHash);
  return true;
}

bool UserAuthService::login(const QString& username, const QString& password,
  QString* error) {
  logout();
  const QString trimmedLogin = username.trimmed();
  if (trimmedLogin.isEmpty() || password.isEmpty()) {
    setError(error, QStringLiteral("Укажите имя пользователя и пароль."));
    return false;
  }
  if (!ensureWordlist(error)) {
    return false;
  }

  QList<UserAccountInfo> accounts;
  if (!d->loadAccounts(&accounts, error)) {
    return false;
  }
  const auto index = Private::findAccountIndex(accounts, trimmedLogin);
  if (!index) {
    setError(error, QStringLiteral("Пользователь не найден."));
    return false;
  }
  const UserAccountInfo info = accounts.at(*index);

  QFile authFile(d->authFilePath(info.userHash));
  if (!authFile.open(QIODevice::ReadOnly)) {
    setError(error, QStringLiteral("Файл профиля auth.enc не найден."));
    return false;
  }
  const QByteArray authData = authFile.readAll();
  QByteArray salt;
  QByteArray encryptedSeed;
  AuthKdfParams decodedParams;
  if (!Extensions::Users::Crypto::decodeAuthFile(authData, &salt,
    &encryptedSeed, &decodedParams, error)) {
    if (error && error->isEmpty()) {
      *error = QStringLiteral("Неверный пароль или повреждённый профиль.");
    }
    return false;
  }

  QByteArray masterSeed;
  QByteArray encKey;
  QByteArray storeKey;
  SecretsGuard guard{ &masterSeed, &encKey, &storeKey };

  IdentityKeys keys;
  try {
    using namespace Extensions::Users::Crypto;
    encKey = deriveEncryptionKey(password, salt, decodedParams);
    QString phrase = decryptSeedPhrase(encryptedSeed, encKey);
    const QStringList words = phrase.simplified().split(' ', Qt::SkipEmptyParts);
    phrase.fill(QChar(0));
    phrase.clear();
    Bip39 bip39(&d->resources);
    masterSeed = bip39.mnemonicToSeed(words);

    if (computeUserHash(masterSeed) != info.userHash) {
      setError(error, QStringLiteral("Неверный пароль или повреждённый профиль."));
      return false;
    }
    QString keyError;
    const auto derivedKeys = Identity::fromMasterSeed(masterSeed, &keyError);
    if (!derivedKeys || derivedKeys->userHash != info.userHash) {
      setError(error, QStringLiteral("Неверный пароль или повреждённый профиль."));
      return false;
    }
    keys = *derivedKeys;
    storeKey = deriveDatabaseKey(masterSeed);
  }
  catch (const std::exception&) {
    setError(error, QStringLiteral("Неверный пароль или повреждённый профиль."));
    return false;
  }

  QString displayName = info.displayName.trimmed().isEmpty()
    ? info.username : info.displayName.trimmed();
  IdentityCard card;
  QFile cardFile(d->cardFilePath(info.userHash));
  if (cardFile.open(QIODevice::ReadOnly)) {
    const QJsonDocument doc = QJsonDocument::fromJson(cardFile.readAll());
    if (doc.isObject()) {
      const auto parsed = IdentityCard::fromJson(doc.object());
      if (parsed && Identity::verifyCard(*parsed)
        && parsed->userHash == info.userHash
        && Identity::cardMatchesKeys(keys, *parsed)) {
        card = *parsed;
        if (!card.displayName.trimmed().isEmpty()) {
          displayName = card.displayName.trimmed();
        }
      }
    }
  }
  if (card.userHash.isEmpty()) {
    card = Identity::createCard(keys, displayName);
  }

  accounts[*index].lastLoginMs = QDateTime::currentMSecsSinceEpoch();
  QString registryError;
  d->saveAccounts(accounts, &registryError);

  auto newSession = std::make_shared<UserAuthSession>();
  newSession->userHash = info.userHash;
  newSession->username = info.username;
  newSession->displayName = displayName;
  newSession->keys = keys;
  newSession->card = card;
  newSession->storeKey = storeKey;
  newSession->profileDir = QDir(d->profileDirPath(info.userHash));
  d->session = newSession;
  keys.wipe();

  const QString sessionUserHash = d->session->userHash;
  emit loggedIn(sessionUserHash);
  return true;
}

bool UserAuthService::importSeedPhrase(const QString& seedPhraseText,
  const QString& password, const QString& username,
  const QString& displayName, QString* error) {
  logout();
  const QStringList words = seedPhraseText.simplified().split(' ', Qt::SkipEmptyParts);
  if (words.size() != 12 && words.size() != 24) {
    setError(error, QStringLiteral("Seed-фраза должна содержать 12 или 24 слова."));
    return false;
  }
  const QString trimmedUsername = username.trimmed();
  if (trimmedUsername.isEmpty()) {
    setError(error, QStringLiteral("Имя пользователя не может быть пустым."));
    return false;
  }
  if (password.isEmpty()) {
    setError(error, QStringLiteral("Пароль не может быть пустым."));
    return false;
  }
  if (!ensureWordlist(error)) {
    return false;
  }

  QList<UserAccountInfo> accounts;
  if (!d->loadAccounts(&accounts, error)) {
    return false;
  }
  if (Private::usernameTaken(accounts, trimmedUsername)) {
    setError(error, QStringLiteral("Пользователь с таким именем уже зарегистрирован."));
    return false;
  }

  QByteArray masterSeed;
  QByteArray encKey;
  QByteArray storeKey;
  SecretsGuard guard{ &masterSeed, &encKey, &storeKey };

  IdentityKeys keys;
  try {
    Bip39 bip39(&d->resources);
    masterSeed = bip39.mnemonicToSeed(words);
  }
  catch (const std::exception& exception) {
    setError(error, QStringLiteral("Некорректная seed-фраза: %1")
      .arg(QString::fromUtf8(exception.what())));
    return false;
  }

  try {
    using namespace Extensions::Users::Crypto;
    const QString userHash = computeUserHash(masterSeed);
    for (const UserAccountInfo& info : accounts) {
      if (info.userHash == userHash) {
        setError(error, QStringLiteral(
          "Пользователь с таким ключом уже зарегистрирован — выполните вход по паролю."));
        return false;
      }
    }
    if (QFile::exists(d->authFilePath(userHash))) {
      setError(error, QStringLiteral(
        "Пользователь с таким ключом уже зарегистрирован — выполните вход по паролю."));
      return false;
    }

    QString keyError;
    const auto derivedKeys = Identity::fromMasterSeed(masterSeed, &keyError);
    if (!derivedKeys) {
      setError(error, QStringLiteral("Не удалось вывести ключи идентичности: %1")
        .arg(keyError));
      return false;
    }
    keys = *derivedKeys;

    const QString effectiveDisplay = displayName.trimmed().isEmpty()
      ? trimmedUsername : displayName.trimmed();
    const IdentityCard card = Identity::createCard(keys, effectiveDisplay);
    const AuthKdfParams params = authKdfParams(AuthKdfPreset::Fast);

    QByteArray salt(crypto_pwhash_SALTBYTES, Qt::Uninitialized);
    randombytes_buf(salt.data(), static_cast<size_t>(salt.size()));
    encKey = deriveEncryptionKey(password, salt, params);
    const QByteArray encryptedSeed = encryptSeedPhrase(words.join(QLatin1Char(' ')), encKey);
    const QByteArray authData = encodeAuthFile(salt, encryptedSeed, params);
    storeKey = deriveDatabaseKey(masterSeed);

    if (!d->writeProfile(userHash, authData, card, error)) {
      return false;
    }

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    UserAccountInfo info;
    info.userHash = userHash;
    info.username = trimmedUsername;
    info.displayName = effectiveDisplay;
    info.createdAtMs = now;
    info.lastLoginMs = now;
    accounts.append(info);
    if (!d->saveAccounts(accounts, error)) {
      d->rollbackProfileFiles(userHash);
      return false;
    }

    auto newSession = std::make_shared<UserAuthSession>();
    newSession->userHash = userHash;
    newSession->username = trimmedUsername;
    newSession->displayName = effectiveDisplay;
    newSession->keys = keys;
    newSession->card = card;
    newSession->storeKey = storeKey;
    newSession->profileDir = QDir(d->profileDirPath(userHash));
    d->session = newSession;
  }
  catch (const std::exception&) {
    setError(error, QStringLiteral("Не удалось импортировать seed-фразу."));
    return false;
  }

  keys.wipe();
  const QString sessionUserHash = d->session->userHash;
  emit loggedIn(sessionUserHash);
  return true;
}

bool UserAuthService::isAuthenticated() const {
  return d->session && d->session->isValid();
}

void UserAuthService::logout() {
  const bool wasAuthenticated = isAuthenticated();
  d->clearSession();
  if (wasAuthenticated) {
    emit loggedOut();
  }
}

std::shared_ptr<const UserAuthSession> UserAuthService::session() const {
  return d->session;
}

IdentityCard UserAuthService::identityCard() const {
  return d->session ? d->session->card : IdentityCard{};
}

IdentityKeys UserAuthService::identityKeys() const {
  return d->session ? d->session->keys : IdentityKeys{};
}

QByteArray UserAuthService::signMessage(const QByteArray& message) const {
  if (!d->session || !d->session->isValid()) {
    return {};
  }
  return Identity::sign(d->session->keys, message);
}
