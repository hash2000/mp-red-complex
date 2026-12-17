#pragma once
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <QString>
#include <memory>

class CollabHostService;

/// Документ гостевой комнаты сервиса (xtype collab-guest-room).
class CollabGuestRoomDocument final : public DocumentWidget {
	Q_OBJECT

public:
	explicit CollabGuestRoomDocument(CollabHostService* host,
		const QString& serviceId, QWidget* parent = nullptr);
	~CollabGuestRoomDocument() override;

	void refresh() override;

protected:
	void onContextAttached() override;

private:
	struct Private;
	std::unique_ptr<Private> d;
};
