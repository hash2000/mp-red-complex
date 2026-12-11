#pragma once
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <memory>

class UsersService;
class UsersRegistryService;
class LoginWidget;
class RegisterWidget;
class QStackedWidget;

/// Документ входа: страницы входа и регистрации. После подтверждения
/// seed-фразы возвращается на вход и автоматически входит с новыми данными.
class LoginDocument final : public DocumentWidget {
	Q_OBJECT
public:
	explicit LoginDocument(UsersService* usersService,
		UsersRegistryService* usersRegistryService, QWidget* parent = nullptr);
	~LoginDocument() override;

	LoginWidget* loginWidget() const;
	RegisterWidget* registerWidget() const;

	void refresh() override;

protected:
	void onContextAttached() override;

private:
	void showLoginPage();
	void showRegisterPage();
	void updateState();

	struct Private;
	std::unique_ptr<Private> d;
};
