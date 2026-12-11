#pragma once
#include <QObject>
#include <memory>

class Resources;
class IUsersRegistryDataProvider;
class CurrentUserService;

class UsersRegistryService : public QObject {
	Q_OBJECT
public:
	explicit UsersRegistryService(
		Resources* resources,
		IUsersRegistryDataProvider* usersRegistryDataProvider);

	~UsersRegistryService() override;

	bool registerUser(const QString& username, const QString& password,
		QStringList& outSeedPhrase, const QString& displayName = {});
	bool restoreFromSeed(const QStringList& seedPhrase, const QString& newPassword,
		const QString& username = {});

	/// Последняя ошибка регистрации/восстановления для формы.
	QString lastError() const;

private:
	class Private;
	std::unique_ptr<Private> d;
};
