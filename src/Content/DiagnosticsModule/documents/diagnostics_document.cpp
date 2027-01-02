#include "Content/DiagnosticsModule/documents/diagnostics_document.h"
#include "Content/DiagnosticsModule/services/diagnostics_service.h"
#include "Content/DiagnosticsModule/widgets/diagnostics_widget.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

#include <QVBoxLayout>

struct DiagnosticsDocument::Private {
	DiagnosticsWidget* widget = nullptr;
};

DiagnosticsDocument::DiagnosticsDocument(DiagnosticsService* service, QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->widget = new DiagnosticsWidget(service, this);

	// След в журнале: по нему видно, что документ открыт, и с каким состоянием.
	qInfo().noquote() << QStringLiteral("Diagnostics: document created, log: %1")
		.arg(service ? service->status().logDirectory : QStringLiteral("unavailable"));

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(d->widget);

	connect(d->widget, &DiagnosticsWidget::statusChanged, this,
		[this](const QString& message, bool error) {
			const auto documentContext = context();
			auto* controller = documentContext ? documentContext->commandController() : nullptr;
			if (!controller) {
				return;
			}

			if (error) {
				controller->printError(message);
			}
			else {
				controller->printSuccess(message);
			}
		});
}

DiagnosticsDocument::~DiagnosticsDocument() = default;

DiagnosticsWidget* DiagnosticsDocument::widget() const {
	return d->widget;
}

void DiagnosticsDocument::refresh() {
	if (d->widget) {
		d->widget->refresh();
	}
}

void DiagnosticsDocument::onContextAttached() {
	// Подсказка вкладки: каталог журнала текущего профиля.
	if (!d->widget || !d->widget->service()) {
		return;
	}

	setVariable(QStringLiteral("location"),
		d->widget->service()->status().logDirectory);
}
