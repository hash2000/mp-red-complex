#include "Content/TextEditorModule/documents/highlighting_rules_document.h"
#include "Content/TextEditorModule/widgets/highlighting_rules_widget.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"

#include <QVBoxLayout>

struct HighlightingRulesDocument::Private {
	HighlightingRulesWidget* widget = nullptr;
};

HighlightingRulesDocument::HighlightingRulesDocument(LanguageService* languages, QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	setTitle(tr("Правила частей текста"));
	setGlyph(QStringLiteral("🎨"));
	setXtype(QStringLiteral("text-chunks"));

	d->widget = new HighlightingRulesWidget(languages, this);
	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(d->widget);

	connect(d->widget, &HighlightingRulesWidget::modifiedChanged, this,
		&DocumentWidget::setModified);
	connect(d->widget, &HighlightingRulesWidget::statusMessage, this,
		[this](const QString& message, bool error) {
			printMessage(message, error);
		});
}

HighlightingRulesDocument::~HighlightingRulesDocument() = default;

HighlightingRulesWidget* HighlightingRulesDocument::widget() const {
	return d->widget;
}

void HighlightingRulesDocument::printMessage(const QString& message, bool error) {
	auto context = this->context();
	auto* controller = context ? context->commandController() : nullptr;
	if (!controller) {
		return;
	}

	const auto text = tr("text-chunks: %1").arg(message);
	if (error) {
		controller->printError(text);
	}
	else {
		controller->printSuccess(text);
	}
}

void HighlightingRulesDocument::refresh() {
	if (d->widget) {
		d->widget->reload();
	}
}

bool HighlightingRulesDocument::save() {
	if (!d->widget) {
		return true;
	}

	QString error;
	if (!d->widget->save(&error)) {
		printMessage(error, true);
		return false;
	}

	setModified(false);
	return true;
}
