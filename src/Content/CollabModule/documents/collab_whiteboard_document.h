#pragma once
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <memory>

class CollabService;
class CollabWhiteboardWidget;

/// Сетевая доска (xtype collab-whiteboard).
class CollabWhiteboardDocument final : public DocumentWidget {
	Q_OBJECT

public:
	explicit CollabWhiteboardDocument(CollabService* service,
		QWidget* parent = nullptr);
	~CollabWhiteboardDocument() override;

	CollabWhiteboardWidget* widget() const;

	void refresh() override;

protected:
	void onContextAttached() override;

private:
	struct Private;
	std::unique_ptr<Private> d;
};
