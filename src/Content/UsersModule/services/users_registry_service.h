#pragma once
#include "Content/UsersModule/data_providers/users_registry/i_users_registry_data_provider.h"
#include "Content/UsersModule/extensions/auth_kdf.h"

#include <QObject>
#include <QVector>
#include <memory>

class Resources;
class IUsersRegistryDataProvider;
class CurrentUserService;
class CommandContext;

class UsersRegistryService : public QObject {
	Q_OBJECT
public:
	explicit UsersRegistryService(
		Resources* resources,
		IUsersRegistryDataProvider* usersRegistryDataProvider,
		std::shared_ptr<CommandContext> globalContext = {});

	~UsersRegistryService() override;

	bool registerUser(const QString& username, const QString& password,
		QStringList& outSeedPhrase, const QString& displayName = {},
		const AuthKdfParams& params = AuthKdfParams{ 0, 0 });
	void registerUserAsync(const QString& username, const QString& password,
		const QString& displayName = {},
		const AuthKdfParams& params = AuthKdfParams{ 0, 0 });
	bool restoreFromSeed(const QStringList& seedPhrase, const QString& newPassword,
		const QString& username = {},
		const AuthKdfParams& params = AuthKdfParams{ 0, 0 });

	AuthKdfParams defaultKdfParams() const;
	QVector<UserAccount> accounts() const;
	bool deleteAccount(const QString& userHash, QString* error = nullptr);

	/// Последняя ошибка регистрации/восстановления для формы.
	QString lastError() const;

signals:
	void registrationFinished(bool success, const QString& error,
		const QStringList& seedPhrase);

private:
	class Private;
	std::unique_ptr<Private> d;
};
