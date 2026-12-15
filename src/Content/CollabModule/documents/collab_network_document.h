#pragma once
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <memory>

class CollabNetworkService;
class CollabNetworkWidget;

/// Документ «Сеть» (xtype collab-network): режим узла, соседи и подключения.
class CollabNetworkDocument final : public DocumentWidget {
	Q_OBJECT

public:
	explicit CollabNetworkDocument(CollabNetworkService* service,
		QWidget* parent = nullptr);
	~CollabNetworkDocument() override;

	CollabNetworkWidget* widget() const;

	void refresh() override;

protected:
	void onContextAttached() override;

private:
	void publishVariables();

	struct Private;
	std::unique_ptr<Private> d;
};
