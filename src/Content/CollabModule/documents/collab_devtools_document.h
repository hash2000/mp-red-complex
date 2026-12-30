#pragma once
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <memory>

class CollabDevToolsWidget;
class CollabHostService;
class CollabNetworkService;
class CollabRoomHostService;
class FormatterPluginManager;
class LanguageService;

/// Документ «Отладка Collab» (xtype `collab-devtools`).
class CollabDevToolsDocument final : public DocumentWidget {
	Q_OBJECT
public:
	CollabDevToolsDocument(CollabHostService* host,
		CollabNetworkService* network, LanguageService* languages,
		FormatterPluginManager* formatters, QWidget* parent = nullptr,
		CollabRoomHostService* roomHost = nullptr);
	~CollabDevToolsDocument() override;

	CollabDevToolsWidget* widget() const;
	void refresh() override;

protected:
	void onContextAttached() override;

private:
	void openInEditor(const QString& text);

	struct Private;
	std::unique_ptr<Private> d;
};
