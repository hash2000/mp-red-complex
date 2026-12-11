#pragma once
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <memory>

class UsersRegistryService;
class RegisterWidget;

/// Документ регистрации (xtype user-register).
class RegisterDocument final : public DocumentWidget {
	Q_OBJECT
public:
	explicit RegisterDocument(UsersRegistryService* usersRegistryService,
		QWidget* parent = nullptr);
	~RegisterDocument() override;

	RegisterWidget* widget() const;

	void refresh() override;

protected:
	void onContextAttached() override;

private:
	struct Private;
	std::unique_ptr<Private> d;
};
