#pragma once
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <memory>

class CollabHostService;
class CollabServicesWidget;

/// Документ «Сервисы» (xtype collab-services, синглтон).
class CollabServicesDocument final : public DocumentWidget {
	Q_OBJECT

public:
	explicit CollabServicesDocument(CollabHostService* host,
		QWidget* parent = nullptr);
	~CollabServicesDocument() override;

	CollabServicesWidget* widget() const;

	void refresh() override;

protected:
	void onContextAttached() override;

private:
	void publishVariables();
	void openService(const QString& serviceId);

	struct Private;
	std::unique_ptr<Private> d;
};
