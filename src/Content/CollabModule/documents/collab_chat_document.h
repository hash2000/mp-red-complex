#pragma once
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <QString>
#include <memory>

class CollabHostService;

/// Документ чата сервиса (xtype collab-chat).
class CollabChatDocument final : public DocumentWidget {
	Q_OBJECT

public:
	explicit CollabChatDocument(CollabHostService* host,
		const QString& chatId, const QString& serviceId = {},
		QWidget* parent = nullptr);
	~CollabChatDocument() override;

	void refresh() override;

protected:
	void onContextAttached() override;

private:
	struct Private;
	std::unique_ptr<Private> d;
};
