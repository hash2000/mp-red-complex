#pragma once
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <memory>

class UsersRegistryService;
class UsersService;
class CollabNamesService;
class CollabHostService;

/// Документ «Пользователи»: локальные профили, регистрация и удаление.
class UsersManagerDocument final : public DocumentWidget {
	Q_OBJECT

public:
	explicit UsersManagerDocument(UsersRegistryService* registry,
		UsersService* users, CollabNamesService* names = nullptr,
		CollabHostService* host = nullptr, QWidget* parent = nullptr);
	~UsersManagerDocument() override;

	void refresh() override;

protected:
	void onContextAttached() override;

private:
	struct Private;
	std::unique_ptr<Private> d;
};
