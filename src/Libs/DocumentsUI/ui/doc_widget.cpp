#include "Libs/DocumentsUI/ui/doc_widget.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/DocumentsUI/ui/main_window.h"
#include "Libs/BaseWidgets/properties/tab_color_editor.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_option.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"
#include "Libs/DocumentsUI/scripting/widgets/i_document_metadata.h"
#include "Libs/DocumentsUI/scripting/widgets/widget_registry.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QFontDatabase>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>

namespace {
/// Общие переменные контекста, в которых документ хранит своё состояние.
const QString kTitleVariable = QStringLiteral("title");
const QString kGlyphVariable = QStringLiteral("glyph");
const QString kModifiedVariable = QStringLiteral("modified");
const QString kColorVariable = QStringLiteral("color");
const QString kXtypeVariable = QStringLiteral("xtype");
const QString kClassNameVariable = QStringLiteral("class.name");
/// Признак участия документа в восстановлении после завершения приложения.
const QString kRestoreVariable = QStringLiteral("session.restore");
/// Адрес или путь, в котором работает документ: подсказка вкладки.
const QString kLocationVariable = QStringLiteral("location");

/// Глиф вкладки, если ни документ, ни тема его не задали.
const QString kDefaultGlyph = QStringLiteral("📄");
} // namespace

struct DocumentWidget::Private {
	QString title;
	/// Явный глиф документа; пустой — глиф берётся из темы.
	QString glyph;
	/// Стандартный глиф из темы (привязка к классу/xtype).
	QString themeGlyph;
	bool modified = false;
	QColor color;
	QString xtype;
	QString className;

	std::shared_ptr<CommandContext> context;
	QMetaObject::Connection variableConnection;
	QMetaObject::Connection globalFontConnection;
	QFont baseFont;
	/// Имена переменных состояния из метаданных типа (кэш на время жизни
	/// контекста/типа документа).
	QStringList documentVariableNames;
	bool documentVariablesResolved = false;
	/// Идёт запись переменной из интерфейса: applyDocumentVariable() не
	/// вызывается, иначе получится петля обратной связи.
	bool applyingDocumentVariable = false;
};

DocumentWidget::DocumentWidget(QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->baseFont = QWidget::font();
}

DocumentWidget::~DocumentWidget() = default;

QString DocumentWidget::title() const {
	return d->title;
}

void DocumentWidget::setTitle(const QString& title) {
	if (d->title == title)
		return;
	d->title = title;
	if (d->context) {
		d->context->setVariable(kTitleVariable, title);
	}
	emit titleChanged(title);
}

QString DocumentWidget::tabTitle() const {
	return d->modified ? QStringLiteral("*") + d->title : d->title;
}

const QString& DocumentWidget::defaultGlyph() {
	return kDefaultGlyph;
}

QString DocumentWidget::glyph() const {
	if (!d->glyph.isEmpty()) {
		return d->glyph;
	}

	return d->themeGlyph.isEmpty() ? kDefaultGlyph : d->themeGlyph;
}

void DocumentWidget::setGlyph(const QString& glyph) {
	if (d->glyph == glyph)
		return;
	d->glyph = glyph;
	if (d->context) {
		// Пустой глиф означает «не задан»: переменная удаляется, и вкладка
		// возвращается к глифу из темы.
		if (glyph.isEmpty()) {
			d->context->removeVariable(kGlyphVariable);
		}
		else {
			d->context->setVariable(kGlyphVariable, glyph);
		}
	}
	emit glyphChanged(this->glyph());
}

QString DocumentWidget::themeGlyph() const {
	return d->themeGlyph;
}

void DocumentWidget::setThemeGlyph(const QString& glyph) {
	if (d->themeGlyph == glyph) {
		return;
	}

	d->themeGlyph = glyph;
	// Действующий глиф мог не измениться (явный глиф документа важнее),
	// но подписчикам важно знать о смене оформления.
	emit glyphChanged(this->glyph());
}

bool DocumentWidget::isModified() const {
	return d->modified;
}

void DocumentWidget::setModified(bool modified) {
	if (d->modified == modified)
		return;
	d->modified = modified;
	if (d->context) {
		d->context->setVariable(kModifiedVariable, modified);
	}
	emit modifiedChanged(modified);
}

QColor DocumentWidget::color() const {
	return d->color;
}

void DocumentWidget::setColor(const QColor& color) {
	if (d->color == color) {
		return;
	}

	d->color = color;
	if (d->context) {
		// Невалидный цвет означает «цвет не задан»: переменная удаляется,
		// чтобы вкладка вернулась к цвету темы.
		if (color.isValid()) {
			d->context->setVariable(kColorVariable, color);
		}
		else {
			d->context->removeVariable(kColorVariable);
		}
	}

	emit colorChanged(color);
}

bool DocumentWidget::isRestorable() const {
	if (!d->context || !d->context->hasVariable(kRestoreVariable)) {
		// Отсутствие признака — обычный документ, который восстанавливается.
		return true;
	}

	return d->context->variable(kRestoreVariable).toBool();
}

void DocumentWidget::setRestorable(bool restorable) {
	if (!d->context) {
		return;
	}

	d->context->setVariable(kRestoreVariable, restorable);
}

QString DocumentWidget::xtype() const {
	return d->xtype;
}

void DocumentWidget::setXtype(const QString& xtype) {
	if (d->xtype == xtype) {
		return;
	}

	d->xtype = xtype;
	d->documentVariablesResolved = false;
	d->documentVariableNames.clear();
	if (d->context) {
		d->context->setVariable(kXtypeVariable, xtype);
	}

	emit xtypeChanged(xtype);
}

QString DocumentWidget::className() const {
	return d->className;
}

void DocumentWidget::setClassName(const QString& className) {
	if (d->className == className) {
		return;
	}

	d->className = className;
	d->documentVariablesResolved = false;
	d->documentVariableNames.clear();
	if (d->context) {
		d->context->setVariable(kClassNameVariable, className);
	}
}

std::shared_ptr<CommandContext> DocumentWidget::context() const {
	return d->context;
}

QString DocumentWidget::tabToolTip() const {
	// Подсказка вкладки — стандартная переменная `location`: адрес или путь,
	// в котором работает документ. У документов с алиасом (`location` →
	// `path`) значение берётся из реальной переменной.
	if (!d->context) {
		return QString();
	}

	return d->context->variable(kLocationVariable).toString();
}

void DocumentWidget::setContext(const std::shared_ptr<CommandContext>& context) {
	if (d->context == context) {
		return;
	}

	if (d->context) {
		QObject::disconnect(d->variableConnection);
		QObject::disconnect(d->globalFontConnection);
	}

	d->context = context;
	d->documentVariablesResolved = false;
	d->documentVariableNames.clear();
	if (context) {
		// Собственные переменные контекста — источник состояния документа.
		// Если их ещё нет, в контекст записываются текущие значения.
		const auto own = context->ownVariables();

		if (own.contains(kTitleVariable)) {
			const auto value = own.value(kTitleVariable).toString();
			if (d->title != value) {
				d->title = value;
				emit titleChanged(value);
			}
		}
		else {
			context->setVariable(kTitleVariable, d->title);
		}

		if (own.contains(kGlyphVariable)) {
			const auto value = own.value(kGlyphVariable).toString();
			if (d->glyph != value) {
				d->glyph = value;
				emit glyphChanged(glyph());
			}
		}
		else if (!d->glyph.isEmpty()) {
			context->setVariable(kGlyphVariable, d->glyph);
		}

		if (own.contains(kModifiedVariable)) {
			const auto value = own.value(kModifiedVariable).toBool();
			if (d->modified != value) {
				d->modified = value;
				emit modifiedChanged(value);
			}
		}
		else {
			context->setVariable(kModifiedVariable, d->modified);
		}

		if (own.contains(kColorVariable)) {
			const auto value = own.value(kColorVariable).value<QColor>();
			if (d->color != value) {
				d->color = value;
				emit colorChanged(value);
			}
		}
		else if (d->color.isValid()) {
			context->setVariable(kColorVariable, d->color);
		}

		if (own.contains(kXtypeVariable)) {
			const auto value = own.value(kXtypeVariable).toString();
			if (d->xtype != value) {
				d->xtype = value;
				emit xtypeChanged(value);
			}
		}
		else if (!d->xtype.isEmpty()) {
			context->setVariable(kXtypeVariable, d->xtype);
		}

		if (own.contains(kClassNameVariable)) {
			d->className = own.value(kClassNameVariable).toString();
		}
		else if (!d->className.isEmpty()) {
			context->setVariable(kClassNameVariable, d->className);
		}

		// Изменения переменных контекста извне подхватываются документом.
		d->variableConnection = QObject::connect(context.get(), &CommandContext::variableChanged,
			this,
			[this](const QString& contextName, const QString& name, const QVariant& oldValue,
				const QVariant& newValue) {
				Q_UNUSED(oldValue);
				if (!d->context || contextName != d->context->nameSpace()) {
					return;
				}

				if (name == kTitleVariable) {
					const auto value = newValue.toString();
					if (d->title != value) {
						d->title = value;
						emit titleChanged(value);
					}
				}
				else if (name == kGlyphVariable) {
					const auto value = newValue.toString();
					if (d->glyph != value) {
						d->glyph = value;
						emit glyphChanged(glyph());
					}
				}
				else if (name == kModifiedVariable) {
					const auto value = newValue.toBool();
					if (d->modified != value) {
						d->modified = value;
						emit modifiedChanged(value);
					}
				}
				else if (name == kColorVariable) {
					const auto value = newValue.value<QColor>();
					if (d->color != value) {
						d->color = value;
						emit colorChanged(value);
					}
				}
				else if (name == kXtypeVariable) {
					const auto value = newValue.toString();
					if (d->xtype != value) {
						d->xtype = value;
						emit xtypeChanged(value);
					}
				}
				else if (name == kClassNameVariable) {
					d->className = newValue.toString();
				}

				// Изменение переменной применяется к полям документа:
				// контекст → UI. Документ сам решает, что ему интересно.
				if (!d->applyingDocumentVariable) {
					applyDocumentVariable(name, newValue);
				}

				// Подсказка вкладки — значение `location`: имя приходит и при
				// записи через него, и при записи через второе имя-алиас.
				if (name == kLocationVariable) {
					emit tabToolTipChanged();
				}

				onContextVariableChanged(name, newValue);
			});

		// Общие параметры шрифта хранятся в глобальном контексте, а сигнал
		// variableChanged документа о них не приходит. У контекста без
		// CommandController (часть тестов) глобального контекста нет.
		if (context->commandController()) {
			if (const auto global = context->globalContext()) {
				d->globalFontConnection = QObject::connect(global.get(),
					&CommandContext::variableChanged, this,
					[this](const QString&, const QString& name, const QVariant&,
						const QVariant&) {
						if (name == QLatin1String(SystemOptions::kDocumentsTextFontSize)
							|| name == QLatin1String(SystemOptions::kDocumentsTextFontFamily)) {
							updateGlobalTextFont(false);
						}
					});
			}
		}
	}

	onContextAttached();

	// `location` — стандартная переменная документа (адрес или путь, в
	// котором он работает; подсказка вкладки). Документ задаёт её сам; если
	// не задал (в том числе через алиас), переменная создаётся пустой.
	if (context && !context->hasVariable(kLocationVariable)) {
		context->setVariable(kLocationVariable, QString());
	}

	// Документ открывается с состоянием из контекста: применяем переменные
	// состояния из метаданных сразу после привязки.
	if (context) {
		for (const auto& name : documentVariables()) {
			if (context->hasVariable(name)) {
				applyDocumentVariable(name, context->variable(name));
			}
		}
		updateGlobalTextFont(true);
	}
	else {
		QWidget::setFont(d->baseFont);
	}
}

void DocumentWidget::updateGlobalTextFont(bool initial) {
	if (!d->context || !d->context->commandController()) {
		return;
	}

	const auto global = d->context->globalContext();
	if (!global) {
		return;
	}

	const int fontSize = qMax(0, global->variable(
		QString::fromLatin1(SystemOptions::kDocumentsTextFontSize), 0).toInt());
	const QString fontFamily = global->variable(
		QString::fromLatin1(SystemOptions::kDocumentsTextFontFamily), QString()).toString();
	onGlobalTextFontChanged(fontSize, fontFamily, initial);
}

void DocumentWidget::onGlobalTextFontChanged(int fontSize, const QString& fontFamily,
	bool initial) {
	Q_UNUSED(initial);
	QFont font = d->baseFont;
	if (fontSize > 0) {
		font.setPointSize(fontSize);
	}
	if (!fontFamily.isEmpty()) {
		font.setFamily(fontFamily);
	}

	if (QWidget::font() != font) {
		QWidget::setFont(font);
	}
}

void DocumentWidget::applyTextFontToEditor(PagedTextEditor* editor, int fontSize,
	const QString& fontFamily, bool initial) {
	if (!editor) {
		return;
	}

	const QFont systemFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
	const int targetSize = fontSize > 0 ? fontSize
		: (initial ? editor->fontSize() : systemFont.pointSize());
	const QString targetFamily = fontFamily.isEmpty()
		? (initial ? editor->font().family() : systemFont.family())
		: fontFamily;

	// Сначала семейство без смены размера: setFontSize пересчитывает масштаб
	// заголовков подсветки только при изменении pointSize.
	if (editor->font().family() != targetFamily) {
		QFont familyFont = editor->font();
		familyFont.setFamily(targetFamily);
		editor->setFont(familyFont);
	}
	if (editor->fontSize() != targetSize) {
		editor->setFontSize(targetSize);
	}
}

QVariant DocumentWidget::variable(const QString& name, const QVariant& defaultValue) {
	if (!d->context || name.isEmpty()) {
		return defaultValue;
	}

	if (d->context->hasVariable(name)) {
		return d->context->variable(name);
	}

	// Значения нет ни в собственном, ни в базовом контексте:
	// создаём переменную со значением по умолчанию.
	d->context->setVariable(name, defaultValue);
	return defaultValue;
}

bool DocumentWidget::setVariable(const QString& name, const QVariant& value) {
	if (!d->context || name.isEmpty()) {
		return false;
	}

	return d->context->setVariable(name, value);
}

bool DocumentWidget::hasVariable(const QString& name) const {
	return d->context && !name.isEmpty() && d->context->hasVariable(name);
}

QStringList DocumentWidget::documentVariables() const {
	if (d->documentVariablesResolved) {
		return d->documentVariableNames;
	}

	d->documentVariablesResolved = true;
	d->documentVariableNames.clear();

	if (!d->context) {
		return d->documentVariableNames;
	}

	auto* controller = DocumentsUiController::from(d->context);
	auto* widgets = controller ? controller->widgets() : nullptr;
	if (!widgets) {
		return d->documentVariableNames;
	}

	const auto type = d->xtype.isEmpty() ? d->className : d->xtype;
	const auto* metadata = widgets->documentMetadata(type);
	if (!metadata) {
		return d->documentVariableNames;
	}

	for (const auto& variable : metadata->variables()) {
		if (!variable.name.isEmpty()) {
			d->documentVariableNames.append(variable.name);
		}
	}

	return d->documentVariableNames;
}

bool DocumentWidget::setDocumentVariable(const QString& name, const QVariant& value) {
	if (!d->context || name.isEmpty()) {
		return false;
	}

	const bool previous = d->applyingDocumentVariable;
	d->applyingDocumentVariable = true;
	const bool result = d->context->setVariable(name, value);
	d->applyingDocumentVariable = previous;
	return result;
}

QWidget* DocumentWidget::createPropertiesEditor(QWidget* parent) {
	auto* w = new QWidget(parent);
	auto* form = new QFormLayout(w);
	form->setLabelAlignment(Qt::AlignRight);
	return w;
}

QList<DocumentPropertyGroup> DocumentWidget::createPropertyGroups(QWidget* parent) {
	Q_UNUSED(parent);
	return { };
}

QWidget* DocumentWidget::createTabPropertiesEditor(QWidget* parent) {
	auto* w = new QWidget(parent);
	auto* form = new QFormLayout(w);
	form->setLabelAlignment(Qt::AlignRight);

	auto* titleEdit = new QLineEdit(title(), w);
	connect(titleEdit, &QLineEdit::textEdited, this, &DocumentWidget::setTitle);

	auto* glyphEdit = new QLineEdit(glyph(), w);
	glyphEdit->setMaxLength(4);
	connect(glyphEdit, &QLineEdit::textEdited, this, &DocumentWidget::setGlyph);

	// Цвет вкладки: образец цвета, выбор и сброс к цвету темы.
	auto* colorEditor = new TabColorEditor(w);
	colorEditor->setObjectName(QStringLiteral("DocumentColorEditor"));
	colorEditor->setColor(color());
	colorEditor->setDialogTitle(tr("Цвет вкладки"));
	connect(colorEditor, &TabColorEditor::colorChanged, this, &DocumentWidget::setColor);
	connect(this, &DocumentWidget::colorChanged, colorEditor, &TabColorEditor::setColor);

	auto* modified = new QCheckBox(w);
	modified->setChecked(isModified());
	// Галочка только показывает состояние. Disabled-стиль темы может скрывать
	// отметку, поэтому оставляем её включённой, но прозрачной для мыши.
	modified->setAttribute(Qt::WA_TransparentForMouseEvents, true);
	modified->setFocusPolicy(Qt::NoFocus);
	modified->setToolTip(tr("Признак несохранённых изменений (только чтение)"));
	connect(this, &DocumentWidget::modifiedChanged, modified, &QCheckBox::setChecked);

	auto* xtypeLabel = new QLabel(xtype().isEmpty() ? QStringLiteral("—") : xtype(), w);
	xtypeLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
	connect(this, &DocumentWidget::xtypeChanged, xtypeLabel, [xtypeLabel](const QString& value) {
		xtypeLabel->setText(value.isEmpty() ? QStringLiteral("—") : value);
	});

	form->addRow(tr("Заголовок:"), titleEdit);
	form->addRow(tr("Значок:"), glyphEdit);
	form->addRow(tr("Цвет вкладки:"), colorEditor);
	form->addRow(tr("Тип:"), xtypeLabel);
	form->addRow(tr("Изменён:"), modified);
	return w;
}

bool DocumentWidget::showProperties(const QString& groupId) {
	// Документы создаются как дочерние виджеты окна, поэтому оболочка
	// находится по цепочке родителей. Без окна показывать панель некому.
	for (QWidget* parent = parentWidget(); parent; parent = parent->parentWidget()) {
		if (auto* window = qobject_cast<MainWindow*>(parent)) {
			return window->showDocumentProperties(this, groupId);
		}
	}

	return false;
}

bool DocumentWidget::maybeClose() {
	if (!isModified())
		return true;

	const auto r = QMessageBox::question(
		this, tr("Несохранённые изменения"),
		tr("Сохранить изменения в «%1»?").arg(title()),
		QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
		QMessageBox::Save);

	if (r == QMessageBox::Cancel)
		return false;

	if (r == QMessageBox::Save)
		return save();

	return true;
}

void DocumentWidget::closeEvent(QCloseEvent* e) {
	if (maybeClose())
		e->accept();
	else
		e->ignore();
}
