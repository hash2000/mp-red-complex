#include "Content/CollabModule/documents/collab_devtools_document.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Libs/CollabNet/collab_network_service.h"
#include "Content/CollabModule/widgets/collab_devtools_widget.h"
#include "Libs/BaseWidgets/editor/formatters/formatter_plugin_manager.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/DocumentsUI/ui/main_window.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"

#include <QVBoxLayout>

struct CollabDevToolsDocument::Private {
	CollabHostService* host = nullptr;
	CollabNetworkService* network = nullptr;
	CollabDevToolsWidget* widget = nullptr;
};

CollabDevToolsDocument::CollabDevToolsDocument(CollabHostService* host,
	CollabNetworkService* network, LanguageService* languages,
	FormatterPluginManager* formatters, QWidget* parent,
	CollabRoomHostService* roomHost)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->host = host;
	d->network = network;
	d->widget = new CollabDevToolsWidget(host, network, languages,
		formatters, this, roomHost);
	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(d->widget);
	connect(d->widget, &CollabDevToolsWidget::openInEditorRequested, this,
		&CollabDevToolsDocument::openInEditor);
}

CollabDevToolsDocument::~CollabDevToolsDocument() = default;

CollabDevToolsWidget* CollabDevToolsDocument::widget() const {
	return d->widget;
}

void CollabDevToolsDocument::refresh() {
	if (d->widget) {
		d->widget->refresh();
	}
}

void CollabDevToolsDocument::onContextAttached() {
	setVariable(QStringLiteral("location"), QStringLiteral("Отладка Collab"));
	setVariable(QStringLiteral("title"), QStringLiteral("Отладка Collab"));
}

void CollabDevToolsDocument::openInEditor(const QString& text) {
	auto* controller = context() ? context()->commandController() : nullptr;
	auto* ui = DocumentsUiController::from(context());
	auto* window = ui ? ui->mainWindow() : nullptr;
	if (!controller || !window) {
		return;
	}
	QVariantMap variables;
	variables.insert(QStringLiteral("data"), text);
	window->createDocumentFromDialog({ QStringLiteral("buffer-editor") },
		nullptr, context() ? context()->globalContext() : nullptr, variables);
}
