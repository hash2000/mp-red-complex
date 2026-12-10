#pragma once
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <memory>

class CollabService;
class CollabTextWidget;

/// Сетевой текстовый документ (xtype collab-text).
class CollabTextDocument final : public DocumentWidget {
	Q_OBJECT

public:
	explicit CollabTextDocument(CollabService* service, QWidget* parent = nullptr);
	~CollabTextDocument() override;

	CollabTextWidget* widget() const;

	void refresh() override;

protected:
	void onContextAttached() override;

private:
	struct Private;
	std::unique_ptr<Private> d;
};
