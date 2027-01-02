#include "Content/DocumentsModule/documents/document_tags_document.h"
#include "Content/DocumentsModule/widgets/document_tags_widget.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/DocumentsUI/scripting/widgets/widget_registry.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/documents/i_document_tags.h"
#include "Libs/EngineAbstractions/services/services_registry.h"

#include <QCoreApplication>
#include <QFormLayout>
#include <QLabel>
#include <QVBoxLayout>

#include <algorithm>

namespace {
const QString kClassVariable = QStringLiteral("class");
}

struct DocumentTagsDocument::Private {
	DocumentTagsWidget* widget = nullptr;
	IDocumentTags* tags = nullptr;
	bool applyingClass = false;
};

const QString& DocumentTagsDocument::xtype() {
	static const QString value = QStringLiteral("document-tags");
	return value;
}

const QString& DocumentTagsDocument::className() {
	static const QString value = QStringLiteral("Content.Documents.DocumentTags");
	return value;
}

DocumentTagsDocument::DocumentTagsDocument(QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	setObjectName(QStringLiteral("DocumentTagsDocument"));
	setGlyph(QStringLiteral("🏷"));
	setTitle(tr("Теги документов"));

	d->widget = new DocumentTagsWidget(this);
	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(d->widget);

	connect(d->widget, &DocumentTagsWidget::changed, this, [this] {
		setModified(true);
	});
	connect(d->widget, &DocumentTagsWidget::saveRequested, this, [this] {
		save();
	});
	connect(d->widget, &DocumentTagsWidget::classChanged, this,
		[this](const QString& className) {
			if (d->applyingClass || className.isEmpty()) {
				return;
			}
			setVariable(kClassVariable, className);
		});
}

DocumentTagsDocument::~DocumentTagsDocument() = default;

DocumentTagsWidget* DocumentTagsDocument::widget() const {
	return d->widget;
}

void DocumentTagsDocument::onContextAttached() {
	d->tags = nullptr;
	if (auto* controller = context() ? context()->commandController() : nullptr) {
		if (auto* services = controller->services()) {
			d->tags = services->get<IDocumentTags>();
		}
	}

	d->widget->setTagsService(d->tags);
	loadTypes();

	// Документ мог быть открыт командой с указанием класса.
	const auto requested = hasVariable(kClassVariable)
		? variable(kClassVariable).toString().trimmed() : QString();
	if (!requested.isEmpty()) {
		selectClassByContext(requested);
	}
	else if (!d->widget->selectedClass().isEmpty()) {
		setVariable(kClassVariable, d->widget->selectedClass());
	}
}

void DocumentTagsDocument::onContextVariableChanged(const QString& name,
	const QVariant& value) {
	if (name != kClassVariable) {
		return;
	}

	selectClassByContext(value.toString());
}

void DocumentTagsDocument::loadTypes() {
	auto* controller = context() ? context()->commandController() : nullptr;
	auto* ui = DocumentsUiController::from(controller);
	auto* registry = ui ? ui->widgets() : nullptr;
	if (!registry) {
		return;
	}

	auto types = registry->types();
	std::sort(types.begin(), types.end(), [](const auto& left, const auto& right) {
		const int byClass = QString::localeAwareCompare(left.className, right.className);
		return byClass != 0 ? byClass < 0 : left.xtype < right.xtype;
	});

	QList<QPair<QString, QString>> entries;
	for (const auto& type : types) {
		entries.append({ type.className, type.xtype });
	}

	d->widget->setDocumentTypes(entries);
}

void DocumentTagsDocument::refresh() {
	d->widget->reload();
}

bool DocumentTagsDocument::save() {
	if (!d->tags) {
		printMessage(tr("Сервис тегов недоступен"), true);
		return false;
	}

	QString error;
	if (!d->widget->save(&error)) {
		printMessage(error, true);
		return false;
	}

	setModified(false);
	printMessage(tr("Теги сохранены"), false);
	return true;
}

bool DocumentTagsDocument::maybeClose() {
	if (auto* application = QCoreApplication::instance()) {
		if (application->property("redcomplex.applicationClosing").toBool()) {
			if (isModified()) {
				save();
			}
			return true;
		}
	}

	return DocumentWidget::maybeClose();
}

QWidget* DocumentTagsDocument::createPropertiesEditor(QWidget* parent) {
	auto* editor = new QWidget(parent);
	auto* form = new QFormLayout(editor);
	form->addRow(tr("Класс:"), new QLabel(d->widget->selectedClass(), editor));
	form->addRow(tr("Теги:"), new QLabel(d->widget->statusText(), editor));
	auto* hint = new QLabel(tr("Теги хранятся в базе documents и сопоставлены "
		"полному имени класса документа. Их используют фильтр диалога "
		"создания и команда document-tags."), editor);
	hint->setWordWrap(true);
	form->addRow(hint);
	return editor;
}

void DocumentTagsDocument::selectClassByContext(const QString& className) {
	if (className.isEmpty() || !d->widget) {
		return;
	}

	d->applyingClass = true;
	d->widget->selectClass(className);
	d->applyingClass = false;
}

void DocumentTagsDocument::printMessage(const QString& message, bool error) {
	auto* controller = context() ? context()->commandController() : nullptr;
	if (!controller) {
		return;
	}

	const auto text = tr("document-tags: %1").arg(message);
	if (error) {
		controller->printError(text);
	}
	else {
		controller->printSuccess(text);
	}
}
