#include "Content/SystemRouter/documents/system_router_databases_document.h"
#include "Content/SystemRouter/widgets/system_router_databases_widget.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

#include <QVBoxLayout>

struct SystemRouterDatabasesDocument::Private {
	SystemRouterDatabasesWidget* widget = nullptr;
};

SystemRouterDatabasesDocument::SystemRouterDatabasesDocument(DatabasesService* databases,
	QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	setTitle(tr("Управление базами маршрутизации"));
	setGlyph(QStringLiteral("🗄"));

	d->widget = new SystemRouterDatabasesWidget(databases, this);
	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(d->widget);

	connect(d->widget, &SystemRouterDatabasesWidget::errorOccurred, this,
		[this](const QString& message) {
			printMessage(message, true);
		});
	connect(d->widget, &SystemRouterDatabasesWidget::statusChanged, this,
		[this](const QString&, bool) {
			emit propertiesChanged();
		});
}

SystemRouterDatabasesDocument::~SystemRouterDatabasesDocument() = default;

SystemRouterDatabasesWidget* SystemRouterDatabasesDocument::widget() const {
	return d->widget;
}

void SystemRouterDatabasesDocument::printMessage(const QString& message, bool error) {
	auto context = this->context();
	auto* controller = context ? context->commandController() : nullptr;
	if (!controller) {
		return;
	}

	const auto text = tr("system-router-databases: %1").arg(message);
	if (error) {
		controller->printError(text);
	}
	else {
		controller->printSuccess(text);
	}
}

void SystemRouterDatabasesDocument::refresh() {
	if (d->widget) {
		d->widget->refresh();
	}
	emit propertiesChanged();
}

bool SystemRouterDatabasesDocument::save() {
	// Создание, копирование и удаление выполняются сразу.
	return true;
}
