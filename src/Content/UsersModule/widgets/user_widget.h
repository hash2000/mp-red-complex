#pragma once
#include <QFrame>

#include <memory>

class UsersService;

/// Карточка пользователя: имя, хэш, peerId, публичные ключи и локальные
/// учётные записи. Работает и без входа (показывает «Гость»).
class UserWidget final : public QFrame {
	Q_OBJECT
public:
	explicit UserWidget(UsersService* usersService, QWidget* parent = nullptr);
	~UserWidget() override;

	void refresh();

signals:
	void loginRequested();
	void logoutRequested();

private:
	void setupLayout();

	class Private;
	std::unique_ptr<Private> d;
};
