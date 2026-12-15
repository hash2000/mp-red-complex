#pragma once
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <QString>
#include <memory>

class CollabHostService;
class CollabServiceWidget;

/// Документ сервиса (xtype collab-service), id = serviceId.
class CollabServiceDocument final : public DocumentWidget {
	Q_OBJECT

public:
	explicit CollabServiceDocument(CollabHostService* host,
		const QString& serviceId, QWidget* parent = nullptr);
	~CollabServiceDocument() override;

	CollabServiceWidget* widget() const;

	void refresh() override;

protected:
	void onContextAttached() override;

private:
	void publishVariables();

	struct Private;
	std::unique_ptr<Private> d;
};
