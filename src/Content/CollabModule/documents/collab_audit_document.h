#pragma once
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <QString>
#include <memory>

class CollabHostService;

/// Документ аудита сервиса (xtype collab-audit).
class CollabAuditDocument final : public DocumentWidget {
	Q_OBJECT

public:
	explicit CollabAuditDocument(CollabHostService* host,
		const QString& serviceId, QWidget* parent = nullptr);
	~CollabAuditDocument() override;

	void refresh() override;

protected:
	void onContextAttached() override;

private:
	struct Private;
	std::unique_ptr<Private> d;
};
