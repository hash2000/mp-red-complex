#pragma once

#include "Libs/Identity/identity.h"
#include "Libs/UserAuth/auth_kdf.h"

#include <QByteArray>
#include <QDir>
#include <QMetaType>
#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>

/// Сведения об учётной записи в открытом индексе users/accounts.json.
/// Секреты (пароль, seed-фраза, ключи) здесь не хранятся.
struct UserAccountInfo {
  QString userHash;
  QString username;
  QString displayName;
  qint64 createdAtMs = 0;
  qint64 lastLoginMs = 0;
};

Q_DECLARE_METATYPE(UserAccountInfo)

/// Активная сессия пользователя: ключи идентичности, карточка и сырой ключ БД.
struct UserAuthSession {
  QString userHash;
  QString username;
  QString displayName;
  IdentityKeys keys;
  IdentityCard card;
  QByteArray storeKey;
  QDir profileDir;

  bool isValid() const;
};

/// Кроссплатформенный сервис входа и регистрации по seed-фразе без UI.
/// Хранит профили в формате десктопа: <rootDir>/users/<userHash>/auth.enc и
/// identity.json, открытый индекс — <rootDir>/users/accounts.json.
class UserAuthService : public QObject {
  Q_OBJECT

public:
  explicit UserAuthService(const QString& rootDir,
    const QString& wordlistSourcePath = QString(), QObject* parent = nullptr);
  ~UserAuthService() override;

  /// Каталог данных по умолчанию: REDCOMPLEX_CHAT_DATA_DIR, иначе AppConfigLocation.
  static QString defaultRootDir();
  QString rootDir() const;

  bool registerUser(const QString& username, const QString& password,
    QStringList* outSeedPhrase = nullptr, const QString& displayName = {},
    AuthKdfParams params = {}, QString* error = nullptr);
  bool login(const QString& username, const QString& password,
    QString* error = nullptr);
  bool importSeedPhrase(const QString& seedPhraseText, const QString& password,
    const QString& username, const QString& displayName = {},
    QString* error = nullptr);

  bool isAuthenticated() const;
  void logout();
  /// Текущая сессия (nullptr после выхода); секреты затираются при logout/деструкторе.
  std::shared_ptr<const UserAuthSession> session() const;
  IdentityCard identityCard() const;
  IdentityKeys identityKeys() const;
  QByteArray signMessage(const QByteArray& message) const;

signals:
  void loggedIn(const QString& userHash);
  void loggedOut();

private:
  bool ensureWordlist(QString* error);
  class Private;
  std::unique_ptr<Private> d;
};
