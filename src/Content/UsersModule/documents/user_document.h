#pragma once
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <memory>

class UsersService;
class UserWidget;

/// Документ профиля (xtype user-profile). Обновляется по loginSuccess/loggedOut.
class UserDocument final : public DocumentWidget {
	Q_OBJECT
public:
	explicit UserDocument(UsersService* usersService, QWidget* parent = nullptr);
	~UserDocument() override;

	UserWidget* widget() const;

	void refresh() override;

protected:
	void onContextAttached() override;

private:
	void updateState();

	struct Private;
	std::unique_ptr<Private> d;
};
