#pragma once
#include <QWidget>

#include <memory>

class UsersRegistryService;
class UsersService;
class CollabNamesService;

/// Список локальных учётных записей: регистрация, восстановление и удаление.
class UsersManagerWidget final : public QWidget {
	Q_OBJECT

public:
	explicit UsersManagerWidget(UsersRegistryService* registry,
		UsersService* users, CollabNamesService* names = nullptr,
		QWidget* parent = nullptr);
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
	QString selectedHash() const;
	QString selectedAliasSubject() const;

	class Private;
	std::unique_ptr<Private> d;
};
