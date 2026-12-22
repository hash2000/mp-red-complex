#pragma once
#include "Libs/Identity/identity.h"

#include <QObject>
#include <QStringList>
#include <memory>
#include <optional>

class IUsersRegistryDataProvider;
class UserView;
class Resources;
class DatabasesService;

/// Сервис управления пользователями.
///
/// После входа держит ключи идентичности, выведенные из seed-фразы: ими
/// подписывается рукопожатие и шифруются сообщения пирам. Ключи не покидают
/// процесс и не передаются серверам.
class UsersService : public QObject {
	Q_OBJECT
public:
	explicit UsersService(
		Resources* resources,
		DatabasesService* databasesService,
		IUsersRegistryDataProvider* usersRegistryDataProvider,
		QObject* parent = nullptr);

	~UsersService() override;

	bool login(
		const QString& username,
		const QString& password);
	/// Асинхронный вход: KDF выполняется в фоновом потоке, UI не блокируется.
	void loginAsync(const QString& username, const QString& password);

	void logout();

	bool isAuthenticated() const;
	bool hasIdentity() const;

	QString currentUserHash();
	QString currentUserName() const;
	/// Отображаемое имя из карточки (может отличаться от логина).
	QString currentDisplayName() const;
	QByteArray currentUserEncryptedSeed();

	/// Профиль вошедшего пользователя (nullptr, если вход не выполнен).
	std::shared_ptr<UserView> currentUser() const;
	/// peerId текущего пользователя; пустая строка без входа.
	QString currentUserPeerId() const;

	/// Имена всех локальных учётных записей этой машины.
	QStringList registeredUsernames() const;

	/// Последняя ошибка входа (для формы), пустая после успеха.
	QString lastError() const;

	/// Публичная карточка для обмена по сети (или nullopt, пока нет входа).
	std::optional<IdentityCard> identityCard() const;
	/// То же в виде JSON — для контактов и рукопожатия.
	QString publicIdentityJson() const;

	QByteArray signMessage(const QByteArray& message) const;
	QByteArray sealMessage(const QByteArray& recipientBoxPublicKey,
		const QByteArray& plaintext) const;
	std::optional<QByteArray> openMessage(const QByteArray& senderBoxPublicKey,
		const QByteArray& sealed) const;

signals:
	void loginSuccess(const UserView& user);
	void loginFinished(bool success, const QString& error);
	void loggedOut();
private:
	class Private;
	std::unique_ptr<Private> d;
};
