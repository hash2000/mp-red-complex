#pragma once
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <memory>

class CollabHostService;

/// Документ «Коридор»: общий браузер комнат сервера.
class CollabLobbyDocument final : public DocumentWidget {
	Q_OBJECT

public:
	explicit CollabLobbyDocument(CollabHostService* host,
		QWidget* parent = nullptr);
	~CollabLobbyDocument() override;

	void refresh() override;

protected:
	void onContextAttached() override;

private:
	void openRoom(const QString& serviceId, const QString& documentId,
		const QString& documentClass, const QString& hostPeerHex);

	struct Private;
	std::unique_ptr<Private> d;
};
