#pragma once
#include <QString>
#include <QVector>
#include <set>
#include <memory>

struct UserAccount {
	QString userHash;
	QString username;
	QString displayName;
	qint64 createdAt = 0;
	qint64 lastLogin = 0;
};

class IUsersRegistryDataProvider {
public:
	virtual ~IUsersRegistryDataProvider() = default;

	virtual bool addUser(const QString& userHash, const QString& username) = 0;
	virtual QString getUserHashByUsername(const QString& username) const = 0;
	virtual bool updateLastLogin(const QString& userHash) = 0;
	virtual bool removeUser(const QString& userHash) = 0;
	virtual QStringList listUsernames() const = 0;
	virtual QVector<UserAccount> listAccounts() const = 0;
};
