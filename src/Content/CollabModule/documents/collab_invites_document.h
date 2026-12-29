#pragma once

#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <memory>

class CollabHostService;
class CollabInvitesWidget;

/// Документ таблицы выданных приглашений узла (xtype `collab-invites`).
/// Фильтр по сервису хранится в переменной контекста `collab.service`.
class CollabInvitesDocument final : public DocumentWidget {
	Q_OBJECT

public:
	explicit CollabInvitesDocument(CollabHostService* host,
		QWidget* parent = nullptr);
	~CollabInvitesDocument() override;

	CollabInvitesWidget* widget() const;
	void refresh() override;

protected:
	void onContextAttached() override;

private:
	void syncFilterFromContext();
	void publishVariables();
	void updateLocation();

	struct Private;
	std::unique_ptr<Private> d;
};
