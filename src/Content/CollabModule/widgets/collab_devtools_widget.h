#pragma once
#include "Content/CollabModule/services/collab_debug_event.h"

#include <QWidget>

#include <memory>

class CollabHostService;
class CollabNetworkService;
class FormatterPluginManager;
class LanguageService;

/// Отладочная панель сетевых событий Collab.
class CollabDevToolsWidget final : public QWidget {
	Q_OBJECT
public:
	CollabDevToolsWidget(CollabHostService* host,
		CollabNetworkService* network, LanguageService* languages,
		FormatterPluginManager* formatters, QWidget* parent = nullptr);
	~CollabDevToolsWidget() override;

public slots:
	void refresh();

signals:
	void openInEditorRequested(const QString& text);

private:
	void addEvent(const CollabDebugEvent& event);
	void openEventTab(int row);

	class Private;
	std::unique_ptr<Private> d;
};
