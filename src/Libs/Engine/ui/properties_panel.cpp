#include "Libs/Engine/ui/properties_panel.h"
#include "Libs/Engine/ui/glyph_tool_button.h"
#include "Libs/Engine/ui/doc_widget.h"
#include "Libs/BaseWidgets/properties/elided_path_field.h"
#include "Libs/BaseWidgets/properties/properties_group_widget.h"
#include "Libs/BaseWidgets/properties/properties_list_widget.h"
#include "Libs/BaseWidgets/properties/property_mime.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_node_clipboard.h"
#include "Libs/BaseWidgets/tree_view/tree_node_glyph.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/command_controller.h"
#include "Libs/Engine/scripting/documents/document_state_commands.h"
#include "Libs/Engine/scripting/documents/i_document_state_clipboard.h"
#include "Libs/Engine/scripting/widgets/i_document_metadata.h"
#include "Libs/Engine/scripting/widgets/widget_registry.h"
#include "Libs/Engine/scripting/documents_active_context.h"
#include "Libs/Engine/services/services_registry.h"

#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QColor>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHash>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QPointer>
#include <QScrollArea>
#include <QSet>
#include <QShowEvent>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

/// Идентификаторы групп верхнего уровня.
const QString kDocumentGroup = QStringLiteral("document");
const QString kTabGroup = QStringLiteral("tab");
const QString kContextGroup = QStringLiteral("context");
const QString kContextVariablesGroup = QStringLiteral("context.variables");

/// Имя параметра узла, значение которого — ссылка на команду восстановления
/// состояния контекста.
const QString kRestoreCommandProperty = QStringLiteral("restore-context");
/// Параметр узла: имя переменной контекста, в который вернуть состояние.
const QString kDestinationContextProperty = QStringLiteral("destination-context-name");

/// Есть ли среди mime-типов указанный (без учёта регистра).
bool hasMimeType(const QStringList& mimeTypes, const char* mimeType) {
	for (const auto& raw : mimeTypes) {
		if (raw.trimmed().compare(QLatin1String(mimeType), Qt::CaseInsensitive) == 0) {
			return true;
		}
	}

	return false;
}

/// Компактная квадратная кнопка-глиф в заголовке панели.
///
/// Общий стиль QToolButton задаёт заметные горизонтальные отступы, из-за
/// которых кнопки состояния документа в заголовке выглядят слишком широкими.
void makeCompact(QToolButton* button) {
	button->setFixedSize(22, 22);
	button->setToolButtonStyle(Qt::ToolButtonTextOnly);
	button->setStyleSheet(QStringLiteral("padding: 0px;"));
}

/// Mime-типы состояния документа: служебные пометки узла (команда, параметр
/// команды, контекстная переменная) в контекст документа не возвращаются.
QStringList documentStateMimeTypes(const QStringList& mimeTypes) {
	return PropertyMime::valueMimeTypes(mimeTypes, {
		QString::fromLatin1(PropertyMimeType::kCommand),
		QString::fromLatin1(PropertyMimeType::kCommandParameter)
	});
}

/// Структурированное значение переменной контекста хранится JSON-документом
/// (так его записывает команда `variable`).
QVariant contextValue(const QStringList& mimeTypes, const QVariant& value) {
	if (!hasMimeType(mimeTypes, PropertyMimeType::kJson)) {
		return value;
	}

	const auto type = value.metaType().id();
	if (type == QMetaType::QJsonDocument) {
		return value;
	}
	if (type == QMetaType::QVariantMap || type == QMetaType::QVariantList) {
		return QVariant::fromValue(QJsonDocument::fromVariant(value));
	}

	return value;
}

/// Текстовое представление значения переменной контекста для списка свойств.
QString variableValueText(const QVariant& value) {
	if (!value.isValid()) {
		return QStringLiteral("—");
	}

	// Цвет показываем в обычной для темы форме #rrggbb.
	if (value.canConvert<QColor>()) {
		const auto color = value.value<QColor>();
		if (color.isValid()) {
			return color.name();
		}
	}

	if (value.typeId() == QMetaType::QStringList) {
		return value.toStringList().join(QStringLiteral(", "));
	}

	if (value.typeId() == QMetaType::QVariantList) {
		QStringList parts;
		for (const auto& item : value.toList()) {
			parts << variableValueText(item);
		}

		return parts.join(QStringLiteral(", "));
	}

	const auto text = value.toString();
	if (!text.isEmpty()) {
		return text;
	}

	const auto* typeName = value.typeName();
	return typeName && *typeName
		? QStringLiteral("(%1)").arg(QString::fromLatin1(typeName))
		: QStringLiteral("—");
}

/// Пуст ли редактор свойств: у документа без собственных параметров
/// показывать пустую группу не нужно.
bool editorIsEmpty(QWidget* editor) {
	if (!editor) {
		return true;
	}

	if (auto* form = qobject_cast<QFormLayout*>(editor->layout())) {
		return form->rowCount() == 0;
	}

	auto* layout = editor->layout();
	return !layout || layout->count() == 0;
}

/// Снимает с виджета-значения зависимость минимальной ширины от содержимого.
///
/// Длинный путь, заголовок или адрес не должны растягивать панель свойств:
/// значение получает политику QSizePolicy::Ignored по горизонтали. Метка
/// вдобавок переносит текст, поэтому не требует ширины по самой длинной
/// строке, а строка-контейнер (значение и кнопка) обрабатывается рекурсивно.
///
/// Исключения:
/// - `ElidedPathField` сам управляет шириной и обрезает текст эллипсисом;
/// - кнопки, счётчики и многострочные редакторы сохраняют свою политику:
///   их ширина не зависит от текста значения.
void relaxFieldWidth(QWidget* field) {
	if (!field || qobject_cast<ElidedPathField*>(field)) {
		return;
	}

	auto* label = qobject_cast<QLabel*>(field);
	const bool isLineEdit = qobject_cast<QLineEdit*>(field) != nullptr;
	// Длинные пункты списка (например, названия кодировок) тоже не должны
	// задавать ширину панели.
	const bool isComboBox = qobject_cast<QComboBox*>(field) != nullptr;
	const bool isPlainContainer = field->layout() != nullptr
		&& !qobject_cast<QAbstractButton*>(field)
		&& !qobject_cast<QComboBox*>(field)
		&& !qobject_cast<QAbstractSpinBox*>(field)
		&& !qobject_cast<QTextEdit*>(field);

	if (!label && !isLineEdit && !isComboBox && !isPlainContainer) {
		return;
	}

	auto policy = field->sizePolicy();
	if (policy.horizontalPolicy() != QSizePolicy::Ignored) {
		policy.setHorizontalPolicy(QSizePolicy::Ignored);
		field->setSizePolicy(policy);
	}
	field->setMinimumWidth(0);

	if (label) {
		// Перенос строки: метка не задаёт ширину по самому длинному слову.
		label->setWordWrap(true);
		return;
	}

	// Строка-контейнер (поле и кнопка рядом): внутри действуют те же правила.
	if (isPlainContainer) {
		for (int index = 0; index < field->layout()->count(); index++) {
			if (auto* item = field->layout()->itemAt(index)) {
				relaxFieldWidth(item->widget());
			}
		}
	}
}

/// Поля всех форм внутри содержимого панели не задают её минимальную ширину.
void relaxFormFields(QWidget* root) {
	if (!root) {
		return;
	}

	const auto forms = root->findChildren<QFormLayout*>();
	for (auto* form : forms) {
		for (int row = 0; row < form->rowCount(); row++) {
			auto* item = form->itemAt(row, QFormLayout::FieldRole);
			if (item) {
				relaxFieldWidth(item->widget());
			}
		}
	}
}

} // namespace

struct PropertiesPanel::Private {
	PropertiesPanel* q = nullptr;
	QPointer<DocumentWidget> doc;

	ElidedPathField* header = nullptr;
	QToolButton* saveNodeBtn = nullptr;
	QToolButton* pasteNodeBtn = nullptr;
	QToolButton* refreshBtn = nullptr;
	QScrollArea* scroll = nullptr;
	QLabel* empty = nullptr;

	/// Группы текущего документа: идентификатор → виджет группы.
	QHash<QString, PropertiesGroupWidget*> groups;
	/// Родительская группа для вложенных групп (нужна для раскрытия ветки).
	QHash<QString, QString> groupParents;
	/// Состояние раскрытия переживает перестройку панели.
	QHash<QString, bool> expandedStates;

	/// Панель перестроена, пока была скрыта: при первом показе строим
	/// содержимое ещё раз уже с реальной геометрией.
	bool rebuildOnShow = false;
	/// Группа, к которой нужно прокрутить панель после показа.
	QString pendingReveal;

	// Содержимое группы «Параметры контекста».
	ElidedPathField* contextName = nullptr;
	/// Список переменных создаётся при первом раскрытии вложенной группы.
	QPointer<PropertiesListWidget> contextVariables = nullptr;
	QMetaObject::Connection contextConnection;

	void rebuild();
	/// Строит содержимое панели без учёта видимости.
	void buildNow();
	void updateHeader();
	/// Перечитывает имя контекста и его переменные (после их изменения).
	void updateContext();
	void connectContext();
	/// Применяет к содержимому меры против растягивания панели по ширине.
	void relaxContentWidths();

	PropertiesGroupWidget* addGroup(QWidget* parent, QVBoxLayout* layout,
		const QString& id, const QString& title, bool expanded,
		const QString& parentId = QString());
	QWidget* createContextSection(QWidget* parent);
	QWidget* createContextVariables(QWidget* parent);
	/// Видимые переменные контекста документа в виде свойств только для чтения.
	QList<PropertyData> contextProperties() const;

	// ------------------------------------------------- состояние документа
	/// Контекст, состояние которого сохраняется: документ панели.
	std::shared_ptr<CommandContext> stateContext() const;
	/// JSON узла с переменными контекста и параметром-командой восстановления.
	LazyTreeNodeClipboard::Item clipboardItem() const;
	/// Сообщение об ошибке копирования/вставки: в консоль и подписчикам.
	void reportError(const QString& message) const;
	void reportSuccess(const QString& message) const;
};

void PropertiesPanel::Private::rebuild() {
	rebuildOnShow = q && !q->isVisible();
	buildNow();
}

void PropertiesPanel::Private::buildNow() {
	if (QWidget* old = scroll->takeWidget()) {
		old->deleteLater();   // deleteLater: могли прийти из сигнала самого редактора
	}

	groups.clear();
	groupParents.clear();
	contextName = nullptr;
	contextVariables = nullptr;

	updateHeader();
	refreshBtn->setEnabled(doc != nullptr);
	saveNodeBtn->setEnabled(doc && doc->context());
	pasteNodeBtn->setEnabled(doc && doc->context());

	if (!doc) {
		empty->setText(PropertiesPanel::tr("Нет выбранного документа"));
		scroll->hide();
		empty->show();
		return;
	}

	const auto context = doc->context();

	auto* content = new QWidget(scroll);
	content->setObjectName(QStringLiteral("PropertiesPanelContent"));
	// Содержимое не задаёт минимальную ширину панели: длинные значения
	// сокращаются внутри строк, а ширину панели определяет её владелец.
	content->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	content->setMinimumWidth(0);
	auto* layout = new QVBoxLayout(content);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(6);

	// 1. Свойства документа: редактор документа и его дополнительные группы.
	QWidget* documentEditor = doc->createPropertiesEditor(content);
	const auto documentGroups = doc->createPropertyGroups(content);
	if (!editorIsEmpty(documentEditor) || !documentGroups.isEmpty()) {
		auto* documentGroup = addGroup(content, layout, kDocumentGroup,
			PropertiesPanel::tr("Свойства документа"), /*expanded*/ true);

		auto* groupContent = new QWidget(documentGroup);
		auto* groupLayout = new QVBoxLayout(groupContent);
		groupLayout->setContentsMargins(0, 0, 0, 0);
		groupLayout->setSpacing(4);

		if (documentEditor) {
			groupLayout->addWidget(documentEditor);
		}

		for (const auto& description : documentGroups) {
			auto* group = addGroup(groupContent, groupLayout, description.id,
				description.title, description.expanded, kDocumentGroup);
			if (description.editor) {
				group->setContent(description.editor);
			}
		}

		documentGroup->setContent(groupContent);
	}
	else if (documentEditor) {
		// У документа нет собственных параметров: пустой редактор не нужен.
		documentEditor->deleteLater();
	}

	// 2. Свойства вкладки: заголовок, значок, цвет, тип, изменённость.
	auto* tabEditor = doc->createTabPropertiesEditor(content);
	auto* tabGroup = addGroup(content, layout, kTabGroup,
		PropertiesPanel::tr("Свойства вкладки"), /*expanded*/ true);
	if (tabEditor) {
		tabGroup->setContent(tabEditor);
	}

	// 3. Параметры контекста: имя и (лениво) список переменных.
	if (context) {
		auto* contextGroup = addGroup(content, layout, kContextGroup,
			PropertiesPanel::tr("Параметры контекста"), /*expanded*/ true);
		contextGroup->setContent(createContextSection(contextGroup));
	}

	layout->addStretch(1);
	scroll->setWidget(content);
	relaxContentWidths();
	empty->hide();
	scroll->show();
}

void PropertiesPanel::Private::relaxContentWidths() {
	relaxFormFields(scroll ? scroll->widget() : nullptr);
}

PropertiesGroupWidget* PropertiesPanel::Private::addGroup(QWidget* parent,
	QVBoxLayout* layout, const QString& id, const QString& title, bool expanded,
	const QString& parentId) {
	auto* group = new PropertiesGroupWidget(title, parent);
	group->setGroupId(id);
	group->setProperty("groupId", id);

	const bool initialState = expandedStates.value(id, expanded);
	group->setExpanded(initialState);

	QObject::connect(group, &PropertiesGroupWidget::expandedChanged, q,
		[this, id](bool value) {
			expandedStates.insert(id, value);
			if (value) {
				// Ленивое содержимое построено только что: применяем к нему
				// меры против растягивания панели по ширине.
				relaxContentWidths();
				emit q->groupExpanded(id);
			}
		});

	layout->addWidget(group);
	groups.insert(id, group);
	if (!parentId.isEmpty()) {
		groupParents.insert(id, parentId);
	}

	return group;
}

void PropertiesPanel::Private::updateHeader() {
	header->setText(doc ? doc->glyph() + QLatin1Char(' ') + doc->title() : QString());
}

QWidget* PropertiesPanel::Private::createContextSection(QWidget* parent) {
	const auto context = doc ? doc->context() : nullptr;
	if (!context) {
		return nullptr;
	}

	auto* content = new QWidget(parent);
	auto* layout = new QVBoxLayout(content);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(4);

	// Полное имя контекста, в котором выполняется документ: только для чтения,
	// с эллипсисом и кнопкой копирования полного имени.
	contextName = new ElidedPathField(content);
	contextName->setObjectName(QStringLiteral("PropertiesContextName"));
	contextName->setHint(PropertiesPanel::tr(
		"Полное имя контекста, в котором выполняется документ"));
	contextName->copyButton()->setObjectName(QStringLiteral("PropertiesContextCopy"));
	contextName->copyButton()->setToolTip(PropertiesPanel::tr("Копировать имя контекста"));
	contextName->setText(context->nameSpace());
	layout->addWidget(contextName);

	// Список переменных не загружается заранее: он строится при раскрытии.
	auto* variablesGroup = addGroup(content, layout, kContextVariablesGroup,
		PropertiesPanel::tr("Переменные контекста"), /*expanded*/ false, kContextGroup);
	variablesGroup->setContentFactory([this] {
		return createContextVariables(groups.value(kContextVariablesGroup));
	});

	return content;
}

QWidget* PropertiesPanel::Private::createContextVariables(QWidget* parent) {
	auto* variables = new PropertiesListWidget(parent);
	variables->setObjectName(QStringLiteral("PropertiesContextVariables"));
	variables->setHeaderVisible(false);
	variables->setScrollable(false);
	variables->setProperties(contextProperties());
	contextVariables = variables;
	return variables;
}

QList<PropertyData> PropertiesPanel::Private::contextProperties() const {
	QList<PropertyData> result;
	const auto context = doc ? doc->context() : nullptr;
	if (!context) {
		return result;
	}

	QSet<QString> seen;
	const auto append = [this, &context, &result, &seen](
		const std::shared_ptr<CommandContext>& source, bool own) {
		if (!source) {
			return;
		}

		const QVariantMap variables = source->ownVariables();
		for (auto it = variables.cbegin(); it != variables.cend(); it++) {
			if (seen.contains(it.key())) {
				continue;
			}
			seen.insert(it.key());

			PropertyData data;
			data.id = it.key();
			data.label = it.key();
			data.type = PropertyType::Text;
			data.value = variableValueText(it.value());
			data.readOnly = true;

			QStringList hints;
			hints << (own
				? PropertiesPanel::tr("собственная переменная")
				: PropertiesPanel::tr("унаследована"));

			const auto mimeType = context->variableMimeType(it.key());
			if (!mimeType.isEmpty()) {
				hints << mimeType;
			}

			data.tooltip = hints.join(QStringLiteral(", "));
			result << data;
		}
	};

	// Сначала собственные переменные текущего контекста, затем — по цепочке
	// родителей, от ближайшего к глобальному.
	append(context, true);
	for (auto parent = context->parentContext(); parent;
		parent = parent->parentContext()) {
		append(parent, false);
	}

	// Значения, которые видны, но не являются собственными ни у одного
	// контекста цепочки (например, подставленные interceptor'ом).
	const auto visible = context->variables();
	for (auto it = visible.cbegin(); it != visible.cend(); it++) {
		if (seen.contains(it.key())) {
			continue;
		}
		seen.insert(it.key());

		PropertyData data;
		data.id = it.key();
		data.label = it.key();
		data.type = PropertyType::Text;
		data.value = variableValueText(it.value());
		data.readOnly = true;
		data.tooltip = PropertiesPanel::tr("унаследована");
		result << data;
	}

	return result;
}

void PropertiesPanel::Private::updateContext() {
	const auto context = doc ? doc->context() : nullptr;
	if (!context) {
		return;
	}

	if (contextName) {
		contextName->setText(context->nameSpace());
	}

	if (contextVariables) {
		contextVariables->setProperties(contextProperties());
		// Значения переменных могли стать длиннее: снова снимаем зависимость
		// ширины списка от содержимого.
		relaxContentWidths();
	}
}

void PropertiesPanel::Private::connectContext() {
	if (contextConnection) {
		QObject::disconnect(contextConnection);
		contextConnection = QMetaObject::Connection();
	}

	const auto context = doc ? doc->context() : nullptr;
	if (!context || !q) {
		return;
	}

	// Переменные контекста меняются и снаружи (другие документы, команды):
	// список обновляется по сигналу контекста.
	contextConnection = QObject::connect(context.get(), &CommandContext::variableChanged,
		q, [this](const QString&, const QString&, const QVariant&, const QVariant&) {
			updateContext();
		});
}

PropertiesPanel::PropertiesPanel(QWidget* parent)
	: QWidget(parent), d(std::make_unique<Private>()) {
	d->q = this;

	auto* root = new QVBoxLayout(this);
	root->setContentsMargins(8, 8, 8, 8);
	root->setSpacing(8);

	auto* top = new QHBoxLayout;
	// Заголовок активного документа: длинное название сокращается эллипсисом
	// и не задаёт ширину панели. Кнопка копирования заголовку не нужна.
	d->header = new ElidedPathField(this);
	d->header->setObjectName(QStringLiteral("PropertiesHeaderField"));
	d->header->setCopyButtonVisible(false);
	d->header->setPlaceholderText(QString());
	d->header->label()->setObjectName(QStringLiteral("PropertiesPanelHeader"));

	// Сохранение состояния документа в узел SystemRouter и восстановление
	// переменных контекста из буфера обмена.
	d->saveNodeBtn = new GlyphToolButton(QStringLiteral("💾"),
		tr("Сохранить узел в системный маршрутизатор…"), this);
	d->saveNodeBtn->setObjectName(QStringLiteral("PropertiesSaveNodeButton"));
	makeCompact(d->saveNodeBtn);

	d->pasteNodeBtn = new GlyphToolButton(QStringLiteral("📥"), tr("Вставить узел"), this);
	d->pasteNodeBtn->setObjectName(QStringLiteral("PropertiesPasteNodeButton"));
	makeCompact(d->pasteNodeBtn);

	d->refreshBtn = new GlyphToolButton(QStringLiteral("⟳"), tr("Обновить"), this);
	top->addWidget(d->header, 1);
	top->addWidget(d->saveNodeBtn);
	top->addWidget(d->pasteNodeBtn);
	top->addWidget(d->refreshBtn);

	d->scroll = new QScrollArea(this);
	d->scroll->setObjectName(QStringLiteral("PropertiesScroll"));
	d->scroll->setWidgetResizable(true);
	// Панель прокручивается только по вертикали: длинные значения полей
	// сокращаются, а не растягивают содержимое по горизонтали.
	d->scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	d->scroll->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);

	d->empty = new QLabel(this);
	d->empty->setObjectName(QStringLiteral("EmptyHint"));
	d->empty->setAlignment(Qt::AlignCenter);
	d->empty->setWordWrap(true);
	d->empty->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	d->empty->setMinimumWidth(0);

	root->addLayout(top);
	root->addWidget(d->scroll, 1);
	root->addWidget(d->empty, 1);

	connect(d->refreshBtn, &QToolButton::clicked, this, [this] {
		if (d->doc) {
			d->doc->refresh();
			d->rebuild();
		}
	});

	connect(d->saveNodeBtn, &QToolButton::clicked, this, [this] {
		saveNodeToRouter();
	});

	connect(d->pasteNodeBtn, &QToolButton::clicked, this, [this] {
		pasteNodeFromClipboard();
	});

	d->rebuild();
}

PropertiesPanel::~PropertiesPanel() = default;

void PropertiesPanel::showEvent(QShowEvent* event) {
	QWidget::showEvent(event);

	if (!d->scroll) {
		return;
	}

	// Свойства строились, пока панель была скрыта (страница стека боковых
	// панелей): при первом показе перестраиваем их с реальной геометрией.
	if (d->rebuildOnShow) {
		d->rebuildOnShow = false;
		d->buildNow();
	}

	if (QWidget* content = d->scroll->widget()) {
		content->updateGeometry();
		if (auto* layout = content->layout()) {
			layout->activate();
		}
	}

	// Группа, раскрытая до показа панели, прокручивается к себе уже сейчас.
	if (!d->pendingReveal.isEmpty()) {
		const auto groupId = d->pendingReveal;
		d->pendingReveal.clear();
		if (auto* group = d->groups.value(groupId)) {
			QPointer<PropertiesGroupWidget> guard(group);
			QTimer::singleShot(0, this, [this, guard] {
				if (guard && d->scroll) {
					d->scroll->ensureWidgetVisible(guard);
				}
			});
		}
	}
}

void PropertiesPanel::setDocument(DocumentWidget* doc) {
	if (d->doc == doc) return;
	if (d->doc) disconnect(d->doc, nullptr, this, nullptr);

	d->doc = doc;
	if (doc) {
		connect(doc, &DocumentWidget::titleChanged, this, [this] { d->updateHeader(); });
		connect(doc, &DocumentWidget::glyphChanged, this, [this] { d->updateHeader(); });
		connect(doc, &DocumentWidget::propertiesChanged, this, [this] { d->rebuild(); });
	}
	d->connectContext();
	d->rebuild();
}

DocumentWidget* PropertiesPanel::document() const {
	return d->doc;
}

void PropertiesPanel::revealGroup(const QString& groupId) {
	if (groupId.isEmpty()) {
		return;
	}

	if (!d->groups.contains(groupId)) {
		// Групп ещё нет (панель только что привязана к документу) — перестроим.
		d->rebuild();
	}

	if (!d->groups.contains(groupId)) {
		return;
	}

	// Раскрываем ветку сверху вниз: вложенная группа видна только внутри
	// раскрытой родительской.
	QStringList branch;
	for (QString current = groupId; !current.isEmpty();
		current = d->groupParents.value(current)) {
		branch.prepend(current);
	}

	for (const auto& id : branch) {
		if (auto* group = d->groups.value(id)) {
			group->setExpanded(true);
		}
	}

	if (!isVisible()) {
		// Панель ещё не показана: прокрутим к группе после её появления.
		d->pendingReveal = groupId;
		return;
	}

	if (auto* group = d->groups.value(groupId)) {
		QPointer<PropertiesGroupWidget> guard(group);
		QTimer::singleShot(0, this, [this, guard] {
			if (guard && d->scroll) {
				d->scroll->ensureWidgetVisible(guard);
			}
		});
	}
}

bool PropertiesPanel::isGroupExpanded(const QString& groupId) const {
	auto* group = d->groups.value(groupId);
	return group && group->isExpanded();
}

QStringList PropertiesPanel::groupIds() const {
	auto ids = d->groups.keys();
	ids.sort();
	return ids;
}

// --------------------------------------------------- состояние документа
std::shared_ptr<CommandContext> PropertiesPanel::Private::stateContext() const {
	return doc ? doc->context() : nullptr;
}

void PropertiesPanel::Private::reportError(const QString& message) const {
	if (const auto context = doc ? doc->context() : nullptr) {
		if (auto* controller = context->commandController()) {
			controller->printError(message);
		}
	}

	emit q->errorOccurred(message);
}

void PropertiesPanel::Private::reportSuccess(const QString& message) const {
	if (const auto context = doc ? doc->context() : nullptr) {
		if (auto* controller = context->commandController()) {
			controller->printSuccess(message);
		}
	}
}

LazyTreeNodeClipboard::Item PropertiesPanel::Private::clipboardItem() const {
	LazyTreeNodeClipboard::Item item;

	const auto context = stateContext();
	if (!context) {
		return item;
	}

	// Документ фиксирует текущее состояние интерфейса в контексте (например,
	// fetch-api пишет поля запроса при каждой правке, но перед копированием
	// это делается гарантированно).
	if (doc) {
		doc->flushDocumentVariables();
	}

	// Имя узла — значение переменной `title` контекста документа.
	item.name = context->variable(QStringLiteral("title")).toString().trimmed();

	// Переменные состояния из метаданных типа документа: только они при
	// выполнении узла попадают в контекст команды (маркер
	// application/x-mp-context-variable).
	const IDocumentMetadata* metadata = nullptr;
	if (auto* controller = context->commandController()) {
		if (auto* widgets = controller->widgets()) {
			const auto type = doc ? doc->xtype() : QString();
			metadata = widgets->documentMetadata(
				type.isEmpty() && doc ? doc->className() : type);
		}
	}

	QMap<QString, QStringList> metadataMimeTypes;
	if (metadata) {
		for (const auto& variable : metadata->variables()) {
			metadataMimeTypes.insert(variable.name, variable.mimeTypes);
		}
	}

	const auto glyphName = TreeNodeGlyph::propertyName();

	const auto addProperty = [&](const QString& name, bool contextVariable) {
		LazyTreeNodeClipboard::Property property;
		property.value = context->variable(name);

		QStringList mimeTypes = context->variableMimeTypes(name);
		if (mimeTypes.isEmpty()) {
			mimeTypes = LazyTreeNodeClipboard::inferredMimeTypes(property.value);
		}
		for (const auto& mimeType : metadataMimeTypes.value(name)) {
			if (!mimeTypes.contains(mimeType, Qt::CaseInsensitive)) {
				mimeTypes.append(mimeType);
			}
		}
		if (contextVariable) {
			mimeTypes << QString::fromLatin1(PropertyMimeType::kContextVariable);
		}
		property.mimeTypes = mimeTypes;

		item.properties.insert(name, property);
	};

	// В узел попадают все собственные переменные контекста: состояние
	// документа сохраняется целиком. Маркер контекстной переменной получают
	// только параметры из метаданных документа и глиф — остальные остаются
	// в узле как обычные значения и в контекст команды не передаются.
	const auto own = context->ownVariables();
	for (auto it = own.cbegin(); it != own.cend(); it++) {
		const bool contextVariable = metadataMimeTypes.contains(it.key())
			|| it.key() == glyphName;
		addProperty(it.key(), contextVariable);
	}

	// Параметры из метаданных, унаследованные из базового контекста.
	for (auto it = metadataMimeTypes.cbegin(); it != metadataMimeTypes.cend(); it++) {
		if (item.properties.contains(it.key()) || !context->hasVariable(it.key())) {
			continue;
		}
		addProperty(it.key(), true);
	}

	// Глиф узла: в метаданных типа документа его нет, но без него состояние
	// документа теряет назначенный значок. Пустой глиф не сохраняется — узел
	// получит глиф по умолчанию.
	if (!item.properties.contains(glyphName) && context->hasVariable(glyphName)) {
		const auto glyph = context->variable(glyphName).toString().trimmed();
		if (!glyph.isEmpty()) {
			LazyTreeNodeClipboard::Property property;
			property.value = glyph;
			property.mimeTypes = { QString::fromLatin1(PropertyMimeType::kText),
				QString::fromLatin1(PropertyMimeType::kContextVariable) };
			item.properties.insert(glyphName, property);
		}
	}

	// Параметр-команда: перезаписывает переменные контекста. Имя контекста
	// не зашивается в текст: узел хранит параметр `destination-context-name`
	// с именем переменной, значение которой подставится при выполнении.
	IDocumentStateClipboard* clipboard = nullptr;
	if (auto* controller = context->commandController()) {
		if (auto* services = controller->services()) {
			clipboard = services->get<IDocumentStateClipboard>();
		}
	}

	QString error;
	if (!clipboard) {
		error = PropertiesPanel::tr(
			"Сохранение состояния недоступно: сервис команд не зарегистрирован");
	}
	else {
		const auto script = clipboard->createRestoreCommand(&error);
		if (!script.isEmpty()) {
			LazyTreeNodeClipboard::Property command;
			command.value = script;
			command.mimeTypes = { QString::fromLatin1(PropertyMimeType::kCommand) };
			item.properties.insert(kRestoreCommandProperty, command);

			// Имя переменной контекста, в который вернуть состояние: при
			// выполнении команды вместо параметра подставится её значение.
			LazyTreeNodeClipboard::Property destination;
			destination.value = DocumentsActiveContext::variableName();
			destination.mimeTypes = {
				QString::fromLatin1(PropertyMimeType::kContextVariableSource) };
			item.properties.insert(kDestinationContextProperty, destination);
			error.clear();
		}
	}

	if (!error.isEmpty()) {
		reportError(error);
	}

	return item;
}

QJsonObject PropertiesPanel::nodeClipboardJson() const {
	return LazyTreeNodeClipboard::toJson(d->clipboardItem());
}

bool PropertiesPanel::saveNodeToRouter() {
	const auto context = d->stateContext();
	if (!context) {
		d->reportError(tr("Нет документа с контекстом для сохранения состояния"));
		return false;
	}

	// Документ фиксирует текущее состояние интерфейса в контексте: диалог
	// читает переменные контекста, поэтому поля должны быть уже записаны.
	if (d->doc) {
		d->doc->flushDocumentVariables();
	}

	auto* controller = context->commandController();
	if (!controller || !controller->commandProcessor()) {
		d->reportError(tr("Сохранение узла недоступно: обработчик команд не найден"));
		return false;
	}

	// Диалог выбора узла — команда модуля SystemRouter: панель не знает его
	// деталей и передаёт команде контекст текущего документа.
	QMap<QString, QString> arguments;
	arguments.insert(QStringLiteral("context"), context->nameSpace());
	return controller->executeCommand(
		QString::fromLatin1(DocumentStateCommands::kSaveNode), arguments);
}

bool PropertiesPanel::copyNodeToClipboard() {
	if (!d->doc || !d->doc->context()) {
		d->reportError(tr("Нет документа с контекстом для сохранения состояния"));
		return false;
	}

	const auto item = d->clipboardItem();
	if (item.isEmpty()) {
		d->reportError(tr("Не удалось собрать состояние документа"));
		return false;
	}

	if (!LazyTreeNodeClipboard::copyToClipboard(item)) {
		d->reportError(tr("Не удалось записать состояние документа в буфер обмена"));
		return false;
	}

	d->reportSuccess(tr("Состояние документа «%1» скопировано в буфер обмена")
		.arg(d->doc->title()));
	return true;
}

bool PropertiesPanel::pasteNodeFromClipboard() {
	const auto context = d->stateContext();
	if (!context) {
		d->reportError(tr("Нет документа с контекстом для восстановления состояния"));
		return false;
	}

	LazyTreeNodeClipboard::Item item;
	QString error;
	if (!LazyTreeNodeClipboard::pasteFromClipboard(&item, &error)) {
		d->reportError(error);
		return false;
	}

	int updated = 0;
	QStringList notWritten;
	for (auto it = item.properties.cbegin(); it != item.properties.cend(); it++) {
		const auto& property = it.value();
		// Параметры узла (команда и имя контекста-получателя) относятся
		// к дереву маршрутизатора, а не к состоянию контекста.
		if (hasMimeType(property.mimeTypes, PropertyMimeType::kCommand)
			|| hasMimeType(property.mimeTypes, PropertyMimeType::kContextVariableSource)) {
			continue;
		}

		if (!context->setVariable(it.key(), contextValue(property.mimeTypes, property.value))) {
			notWritten.append(it.key());
			continue;
		}

		const auto mimeTypes = documentStateMimeTypes(property.mimeTypes);
		if (!mimeTypes.isEmpty()) {
			context->setVariableMimeTypes(it.key(), mimeTypes);
		}
		updated++;
	}

	if (updated == 0) {
		d->reportError(tr("В буфере обмена нет переменных контекста документа"));
		return false;
	}

	if (!notWritten.isEmpty()) {
		d->reportError(tr("Не удалось обновить переменные: %1")
			.arg(notWritten.join(QStringLiteral(", "))));
	}

	d->updateContext();
	d->reportSuccess(tr("Обновлены переменные контекста: %1").arg(updated));
	return true;
}
