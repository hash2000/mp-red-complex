#pragma once
#include <QWidget>

#include <memory>

class UsersRegistryService;
class UsersService;
class CollabNamesService;
class CollabHostService;

/// Список локальных учётных записей: регистрация, восстановление и удаление.
class UsersManagerWidget final : public QWidget {
	Q_OBJECT

public:
	explicit UsersManagerWidget(UsersRegistryService* registry,
		UsersService* users, CollabNamesService* names = nullptr,
		CollabHostService* host = nullptr, QWidget* parent = nullptr);
	~UsersManagerWidget() override;

public slots:
	void refresh();

signals:
	void statusMessage(const QString& message, bool error);
	void registerRequested();

private:
	void removeSelected();
	void restoreAccount();
	void refreshAliases();
	void editAlias();
	void removeAlias();
	void clearAliases();
	void refreshAccess();
	void applyAccessDecision(const QString& decision);
	QString selectedHash() const;
	QString selectedAliasSubject() const;
	QString selectedAccessSubject() const;

	class Private;
	std::unique_ptr<Private> d;
};
