#include "Content/SystemRouter/documents/system_router_node_properties_document.h"
#include "Content/SystemRouter/models/system_router_mime.h"
#include "Content/SystemRouter/services/system_router_service.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/properties/properties_list_widget.h"
#include "Libs/BaseWidgets/properties/property_descriptor_dialog.h"
#include "Libs/BaseWidgets/properties/property_mime.h"
#include "Libs/BaseWidgets/tree_view/tree_node_glyph.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/command_controller.h"
#include "Libs/Engine/scripting/command_processor.h"
#include "Libs/Engine/services/services_registry.h"
#include "Libs/Engine/ui/main_window.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QHash>
#include <QSignalBlocker>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace {

/// Mime-типы, определяющие редактор значения: служебные mime-типы
/// маршрутизатора (команда/параметр) не влияют на тип редактора.
QStringList valueMimeTypes(const QStringList& mimeTypes) {
	return PropertyMime::valueMimeTypes(mimeTypes, {
		QString::fromLatin1(SystemRouterMime::kCommand),
		QString::fromLatin1(SystemRouterMime::kCommandParameter)
	});
}

QString primaryValueMimeType(const QStringList& mimeTypes) {
	return PropertyMime::primaryMimeType(valueMimeTypes(mimeTypes));
}

/// Глиф узла редактируется отдельным полем, в общем списке свойств он не нужен.
bool isGlyphProperty(const QString& name) {
	return TreeNodeGlyph::isProperty(name);
}

} // namespace

class SystemRouterNodePropertiesDocument::Private {
public:
	explicit Private(SystemRouterNodePropertiesDocument* parent)
		: q(parent) {
	}

	SystemRouterNodePropertiesDocument* q;
	SystemRouterService* service = nullptr;
	QVariant nodeId;
	TreeNodePtr node;
	QHash<CommandContext*, QString> editorProperties;

	QLabel* header = nullptr;
	QCheckBox* expandedCheck = nullptr;
	QLineEdit* glyphEdit = nullptr;
	QComboBox* selector = nullptr;
	QToolButton* addButton = nullptr;
	QToolButton* removeButton = nullptr;
	QToolButton* mimeButton = nullptr;
	PropertiesListWidget* list = nullptr;
	QLabel* status = nullptr;

	void setupUi();
	void loadNode();
	void rebuild(const QString& preferredProperty = {});
	void refreshSelector(const QString& preferredProperty = {});
	void updateActions();
	void updateExpandedCheck();
	void updateGlyphEdit();
	void setStatus(const QString& message, bool error);
	void reportError(const QString& message);
	void reportWarning(const QString& message);
	bool persist();
	QString selectedProperty() const;
	/// mime-типы, которые диалог свойства предлагает помимо распространённых:
	/// служебные пометки маршрутизатора и mime-типы языков из базы подсветки.
	QStringList suggestedMimeTypes() const;
	PropertyData propertyData(const QString& name, const QVariant& value) const;
	void onPropertyButtonClick(const QString& name);
	void openCommandEditor(const QString& name);
	void connectEditorContext(const std::shared_ptr<CommandContext>& context,
		const QString& name);
};

void SystemRouterNodePropertiesDocument::Private::setupUi() {
	auto* layout = new QVBoxLayout(q);
	layout->setContentsMargins(6, 6, 6, 6);
	layout->setSpacing(6);

	header = new QLabel(q);
	header->setObjectName(QStringLiteral("SystemRouterNodeHeader"));
	header->setTextInteractionFlags(Qt::TextSelectableByMouse);
	header->setWordWrap(true);
	layout->addWidget(header);

	expandedCheck = new QCheckBox(SystemRouterNodePropertiesDocument::tr("Узел всегда открыт"), q);
	expandedCheck->setObjectName(QStringLiteral("SystemRouterAlwaysExpanded"));
	expandedCheck->setToolTip(SystemRouterNodePropertiesDocument::tr(
		"При загрузке дерева узел раскрывается сразу вместе с вложенными узлами"));
	layout->addWidget(expandedCheck);

	auto* glyphRow = new QHBoxLayout;
	glyphRow->setContentsMargins(0, 0, 0, 0);
	glyphRow->setSpacing(4);

	auto* glyphLabel = new QLabel(SystemRouterNodePropertiesDocument::tr("Глиф:"), q);
	glyphEdit = new QLineEdit(q);
	glyphEdit->setObjectName(QStringLiteral("SystemRouterGlyphEdit"));
	glyphEdit->setMaxLength(8);
	glyphEdit->setPlaceholderText(SystemRouterNodePropertiesDocument::tr("по умолчанию: %1")
		.arg(TreeNodeGlyph::defaultGlyph()));
	glyphEdit->setToolTip(SystemRouterNodePropertiesDocument::tr(
		"Символ перед именем узла в дереве; пусто — глиф по умолчанию"));

	glyphRow->addWidget(glyphLabel);
	glyphRow->addWidget(glyphEdit, 1);
	layout->addLayout(glyphRow);

	auto* tools = new QHBoxLayout;
	tools->setContentsMargins(0, 0, 0, 0);
	tools->setSpacing(4);

	auto* selectorLabel = new QLabel(SystemRouterNodePropertiesDocument::tr("Свойство:"), q);
	selector = new QComboBox(q);
	selector->setObjectName(QStringLiteral("SystemRouterPropertySelector"));
	selector->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

	addButton = new QToolButton(q);
	addButton->setObjectName(QStringLiteral("SystemRouterAddProperty"));
	addButton->setText(QStringLiteral("+"));
	addButton->setToolTip(SystemRouterNodePropertiesDocument::tr("Добавить свойство"));

	removeButton = new QToolButton(q);
	removeButton->setObjectName(QStringLiteral("SystemRouterRemoveProperty"));
	removeButton->setText(QStringLiteral("−"));
	removeButton->setToolTip(SystemRouterNodePropertiesDocument::tr("Удалить свойство"));

	mimeButton = new QToolButton(q);
	mimeButton->setObjectName(QStringLiteral("SystemRouterEditPropertyMime"));
	mimeButton->setText(SystemRouterNodePropertiesDocument::tr("Mime-типы…"));
	mimeButton->setToolTip(SystemRouterNodePropertiesDocument::tr("Изменить набор mime-типов"));

	tools->addWidget(selectorLabel);
	tools->addWidget(selector, 1);
	tools->addWidget(addButton);
	tools->addWidget(removeButton);
	tools->addWidget(mimeButton);
	layout->addLayout(tools);

	list = new PropertiesListWidget(q);
	list->setObjectName(QStringLiteral("SystemRouterNodePropertiesList"));
	list->setHeaderTitle(SystemRouterNodePropertiesDocument::tr("Параметры узла"));
	layout->addWidget(list, 1);

	status = new QLabel(q);
	status->setObjectName(QStringLiteral("SystemRouterNodeStatus"));
	status->setWordWrap(true);
	layout->addWidget(status);

	QObject::connect(addButton, &QToolButton::clicked, q, [this]() {
		const auto descriptor = PropertyDescriptorDialog::request(q,
			SystemRouterNodePropertiesDocument::tr("Добавить свойство"), QString(), QStringList(),
			/*nameEditable*/ true, suggestedMimeTypes());
		if (!descriptor) {
			return;
		}

		if (!q->addProperty(descriptor->name, descriptor->mimeTypes)) {
			return;
		}

		refreshSelector(descriptor->name);
	});

	QObject::connect(removeButton, &QToolButton::clicked, q, [this]() {
		const auto name = selectedProperty();
		if (name.isEmpty()) {
			return;
		}

		q->removeProperty(name);
		refreshSelector();
	});

	QObject::connect(mimeButton, &QToolButton::clicked, q, [this]() {
		const auto name = selectedProperty();
		if (name.isEmpty() || !node) {
			return;
		}

		const auto descriptor = PropertyDescriptorDialog::request(q,
			SystemRouterNodePropertiesDocument::tr("Mime-типы свойства"), name,
			node->propertyMimeTypes(name), /*nameEditable*/ false, suggestedMimeTypes());
		if (!descriptor) {
			return;
		}

		q->setPropertyMimeTypes(name, descriptor->mimeTypes);
	});

	QObject::connect(selector, &QComboBox::currentIndexChanged, q,
		[this](int) {
			updateActions();
		});

	QObject::connect(list, &PropertiesListWidget::propertyChanged, q,
		[this](const QString& name, const QVariant& value) {
			q->setPropertyValue(name, value);
		});

	QObject::connect(list, &PropertiesListWidget::propertyButtonClick, q,
		[this](const QString& name) {
			onPropertyButtonClick(name);
		});

	QObject::connect(expandedCheck, &QCheckBox::toggled, q,
		[this](bool checked) {
			// Флажок отражает значение из базы: при ошибке сохранения
			// возвращаем его в прежнее состояние.
			if (!q->setAlwaysExpanded(checked)) {
				updateExpandedCheck();
			}
		});

	QObject::connect(glyphEdit, &QLineEdit::editingFinished, q,
		[this]() {
			// Поле отражает назначенный глиф: при ошибке сохранения
			// возвращаем прежнее значение.
			if (!q->setGlyph(glyphEdit->text())) {
				updateGlyphEdit();
			}
		});
}

void SystemRouterNodePropertiesDocument::Private::loadNode() {
	node = nullptr;
	if (service && nodeId.isValid() && !nodeId.isNull()) {
		node = service->item(nodeId);
	}

	rebuild();
	if (service && !node && nodeId.isValid() && !nodeId.isNull()) {
		setStatus(SystemRouterNodePropertiesDocument::tr("Узел не найден"), true);
	}
}

void SystemRouterNodePropertiesDocument::Private::rebuild(const QString& preferredProperty) {
	if (!q) {
		return;
	}

	if (node) {
		header->setText(SystemRouterNodePropertiesDocument::tr("Узел: %1\nid: %2")
			.arg(node->name(), node->id().toString()));
	}
	else {
		header->setText(SystemRouterNodePropertiesDocument::tr("Узел не выбран"));
	}

	if (list) {
		QList<PropertyData> properties;
		if (node) {
			const auto values = node->properties();
			for (auto it = values.constBegin(); it != values.constEnd(); it++) {
				if (isGlyphProperty(it.key())) {
					continue;
				}

				properties.append(propertyData(it.key(), it.value()));
			}
		}

		list->setProperties(properties);
	}

	refreshSelector(preferredProperty);
	updateActions();
}

void SystemRouterNodePropertiesDocument::Private::updateExpandedCheck() {
	if (!expandedCheck) {
		return;
	}

	const QSignalBlocker blocker(expandedCheck);
	expandedCheck->setChecked(node && node->expanded());
	expandedCheck->setEnabled(node != nullptr);
}

void SystemRouterNodePropertiesDocument::Private::updateGlyphEdit() {
	if (!glyphEdit) {
		return;
	}

	const QSignalBlocker blocker(glyphEdit);
	glyphEdit->setText(TreeNodeGlyph::assigned(node));
	glyphEdit->setEnabled(node != nullptr);
}

PropertyData SystemRouterNodePropertiesDocument::Private::propertyData(const QString& name,
	const QVariant& value) const {
	const auto mimeTypes = node ? node->propertyMimeTypes(name) : QStringList();
	const auto primary = primaryValueMimeType(mimeTypes);

	PropertyData data;
	data.id = name;
	data.label = name;
	data.tooltip = mimeTypes.isEmpty()
		? SystemRouterNodePropertiesDocument::tr("Mime-типы не заданы")
		: SystemRouterNodePropertiesDocument::tr("Mime-типы: %1").arg(mimeTypes.join(QStringLiteral(", ")));

	if (SystemRouterMime::isCommandProperty(mimeTypes)) {
		// Значение свойства-команды — сам текст скрипта; кнопка открывает
		// его в code-editor.
		data.type = PropertyType::Button;
		data.tooltip += SystemRouterNodePropertiesDocument::tr("\nОткрыть в редакторе кода");
		return data;
	}

	data.type = PropertyMime::editorType(primary);
	data.value = PropertyMime::normalizeValue(value, primary);
	data.defaultValue = PropertyMime::defaultValue(primary);

	if (data.type == PropertyType::Number) {
		PropertyMime::applyNumberLimits(data, primary);
	}
	else if (data.type == PropertyType::PathFile) {
		data.fileFilter = SystemRouterNodePropertiesDocument::tr("Все файлы (*.*)");
	}

	return data;
}

void SystemRouterNodePropertiesDocument::Private::reportError(const QString& message) {
	if (auto* controller = q->context() ? q->context()->commandController() : nullptr) {
		controller->printError(message);
	}

	setStatus(message, true);
	emit q->errorOccurred(message);
}

void SystemRouterNodePropertiesDocument::Private::reportWarning(const QString& message) {
	if (auto* controller = q->context() ? q->context()->commandController() : nullptr) {
		controller->printWarning(message);
	}

	setStatus(message, false);
}


void SystemRouterNodePropertiesDocument::Private::connectEditorContext(
	const std::shared_ptr<CommandContext>& context, const QString& name) {
	if (!context || name.isEmpty() || editorProperties.contains(context.get())) {
		return;
	}

	// Редактор кода держит текст в переменной data: по событию сохранения
	// записываем его в значение свойства-команды. Отдельных записей команд нет.
	editorProperties.insert(context.get(), name);
	QPointer<CommandContext> editorContext(context.get());
	QObject::connect(context.get(), &CommandContext::eventFired, q,
		[this, editorContext](const QString& eventName) {
			if (!editorContext || eventName != CommandContext::documentSaveCompleteEvent()) {
				return;
			}

			const auto name = editorProperties.value(editorContext.get());
			if (name.isEmpty() || !node) {
				return;
			}

			const auto script = editorContext->variable(QStringLiteral("data")).toString();
			const auto oldValue = node->properties().value(name);
			if (!node->setProperty(name, script)) {
				reportError(SystemRouterNodePropertiesDocument::tr(
					"Не удалось записать скрипт свойства %1").arg(name));
				return;
			}

			if (!persist()) {
				node->setProperty(name, oldValue);
				return;
			}

			q->refresh();
		});
	QObject::connect(context.get(), &QObject::destroyed, q, [this, raw = context.get()] {
		editorProperties.remove(raw);
	});
}

void SystemRouterNodePropertiesDocument::Private::openCommandEditor(const QString& name) {
	if (!node || !q->context()) {
		return;
	}

	const auto mimeTypes = node->propertyMimeTypes(name);
	if (!SystemRouterMime::isCommandProperty(mimeTypes)) {
		return;
	}

	auto* controller = q->context()->commandController();
	auto* processor = controller ? controller->commandProcessor() : nullptr;
	auto* window = controller ? controller->mainWindow() : nullptr;
	if (!processor || !window) {
		reportError(SystemRouterNodePropertiesDocument::tr(
			"Не удалось открыть редактор: контроллер или окно недоступны"));
		return;
	}

	// Скрипт — это значение свойства; редактор получает его как data и при
	// сохранении возвращает обратно в свойство.
	const auto script = node->properties().value(name).toString();

	// Имя свойства может содержать пробелы и запятые: в id документа такие
	// символы заменяем, иначе строка команды разберётся неправильно.
	QString safeName;
	safeName.reserve(name.size());
	for (const auto& character : name) {
		const bool allowed = character.isLetterOrNumber()
			|| character == QLatin1Char('_') || character == QLatin1Char('.');
		safeName += allowed ? character : QLatin1Char('-');
	}

	const auto editorId = QStringLiteral("edit-command-%1-%2")
		.arg(node->id().toString(), safeName);
	auto commandContext = q->context()->createScopedContext(
		QStringLiteral("system-router-open-command"));
	commandContext->setVariable(QStringLiteral("data"), script);
	commandContext->setVariableMimeType(QStringLiteral("data"),
		QString::fromLatin1(PropertyMimeType::kShared));

	const auto commandLine = QStringLiteral("documents action=create, target=code-editor, id=%1")
		.arg(editorId);
	if (!processor->execute(commandLine, commandContext)) {
		reportError(SystemRouterNodePropertiesDocument::tr(
			"Не удалось открыть редактор кода"));
		return;
	}

	auto* editor = window->document(editorId);
	if (!editor || !editor->context()) {
		reportError(SystemRouterNodePropertiesDocument::tr(
			"Документ редактора кода не создан"));
		return;
	}

	auto editorContext = editor->context();
	editorContext->setVariable(QStringLiteral("data"), script);
	editorContext->setVariableMimeType(QStringLiteral("data"),
		QString::fromLatin1(PropertyMimeType::kShared));
	connectEditorContext(editorContext, name);
}

void SystemRouterNodePropertiesDocument::Private::onPropertyButtonClick(const QString& name) {
	openCommandEditor(name);
}

void SystemRouterNodePropertiesDocument::Private::refreshSelector(const QString& preferredProperty) {
	if (!selector) {
		return;
	}

	const auto current = preferredProperty.isEmpty()
		? selector->currentData().toString()
		: preferredProperty;
	const QSignalBlocker blocker(selector);
	selector->clear();

	if (node) {
		const auto names = node->properties().keys();
		for (const auto& name : names) {
			if (isGlyphProperty(name)) {
				continue;
			}

			selector->addItem(name, name);
		}
	}

	int index = selector->findData(current);
	if (index < 0 && selector->count() > 0) {
		index = 0;
	}
	selector->setCurrentIndex(index);
	updateActions();
}

void SystemRouterNodePropertiesDocument::Private::updateActions() {
	const bool hasNode = node != nullptr;
	const bool hasProperty = hasNode && !selectedProperty().isEmpty();
	addButton->setEnabled(hasNode);
	removeButton->setEnabled(hasProperty);
	mimeButton->setEnabled(hasProperty);
	updateExpandedCheck();
	updateGlyphEdit();
}

QString SystemRouterNodePropertiesDocument::Private::selectedProperty() const {
	return selector ? selector->currentData().toString() : QString();
}

QStringList SystemRouterNodePropertiesDocument::Private::suggestedMimeTypes() const {
	QStringList result = {
		QString::fromLatin1(SystemRouterMime::kCommand),
		QString::fromLatin1(SystemRouterMime::kCommandParameter),
		QString::fromLatin1(SystemRouterMime::kSecret),
		QString::fromLatin1(SystemRouterMime::kHidden),
		QString::fromLatin1(SystemRouterMime::kCollapsed),
		QString::fromLatin1(SystemRouterMime::kExpanded)
	};

	// mime-типы языков берутся из базы подсветки (`highlighting`): для них
	// просмотр узла показывает значение в text-editor с подсветкой.
	auto* controller = q->context() ? q->context()->commandController() : nullptr;
	auto* services = controller ? controller->services() : nullptr;
	auto* languages = services ? services->get<LanguageService>() : nullptr;
	if (!languages) {
		return result;
	}

	QStringList languageMimeTypes;
	for (const auto* language : languages->languages()) {
		if (!language) {
			continue;
		}

		for (const auto& raw : language->info.mimeTypes) {
			const auto mime = raw.trimmed();
			if (!mime.isEmpty()
				&& !languageMimeTypes.contains(mime, Qt::CaseInsensitive)) {
				languageMimeTypes.append(mime);
			}
		}
	}

	std::sort(languageMimeTypes.begin(), languageMimeTypes.end(),
		[](const QString& left, const QString& right) {
			return QString::localeAwareCompare(left, right) < 0;
		});
	result.append(languageMimeTypes);
	return result;
}

void SystemRouterNodePropertiesDocument::Private::setStatus(const QString& message, bool error) {
	if (!status) {
		return;
	}

	status->setText(message);
	status->setProperty("state", error ? QStringLiteral("error") : QStringLiteral("success"));
	status->style()->unpolish(status);
	status->style()->polish(status);
}

bool SystemRouterNodePropertiesDocument::Private::persist() {
	if (!service || !node) {
		return false;
	}

	if (!service->updateItem(node)) {
		const auto message = service->lastError().isEmpty()
			? SystemRouterNodePropertiesDocument::tr("Не удалось сохранить параметры узла")
			: service->lastError();
		reportError(message);
		return false;
	}

	setStatus(SystemRouterNodePropertiesDocument::tr("Сохранено"), false);
	return true;
}

SystemRouterNodePropertiesDocument::SystemRouterNodePropertiesDocument(SystemRouterService* service,
	const QVariant& nodeId, QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>(this)) {
	d->service = service;
	d->nodeId = nodeId;

	setObjectName(QStringLiteral("SystemRouterNodePropertiesDocument"));
	setGlyph(QStringLiteral("🛠"));
	setTitle(tr("Параметры узла"));

	d->setupUi();
	d->loadNode();
}

SystemRouterNodePropertiesDocument::~SystemRouterNodePropertiesDocument() = default;

QVariant SystemRouterNodePropertiesDocument::nodeId() const {
	return d->nodeId;
}

TreeNodePtr SystemRouterNodePropertiesDocument::node() const {
	return d->node;
}

bool SystemRouterNodePropertiesDocument::alwaysExpanded() const {
	return d->node && d->node->expanded();
}

bool SystemRouterNodePropertiesDocument::setAlwaysExpanded(bool value) {
	if (!d->node || !d->service) {
		return false;
	}

	if (!d->service->setAlwaysExpanded(d->node->id(), value)) {
		const auto message = d->service->lastError().isEmpty()
			? tr("Не удалось сохранить признак «узел всегда открыт»")
			: d->service->lastError();
		d->reportError(message);
		return false;
	}

	d->node->setExpanded(value);
	d->updateExpandedCheck();
	d->setStatus(tr("Сохранено"), false);
	return true;
}

QString SystemRouterNodePropertiesDocument::glyph() const {
	return TreeNodeGlyph::assigned(d->node);
}

bool SystemRouterNodePropertiesDocument::setGlyph(const QString& glyph) {
	if (!d->node || !d->service) {
		return false;
	}

	const auto previous = TreeNodeGlyph::assigned(d->node);
	if (!TreeNodeGlyph::assign(d->node, glyph)) {
		return false;
	}

	if (!d->persist()) {
		TreeNodeGlyph::assign(d->node, previous);
		d->updateGlyphEdit();
		return false;
	}

	// Список свойств не перестраиваем: сохранение приходит из editingFinished
	// (потеря фокуса полем глифа), а перестройка удаляет редакторы, на один из
	// которых фокус как раз переходит. Свойство глифа в списке не показывается.
	d->updateGlyphEdit();
	return true;
}

bool SystemRouterNodePropertiesDocument::addProperty(const QString& name,
	const QStringList& mimeTypes, const QVariant& value) {
	if (!d->node || !d->service) {
		return false;
	}

	const auto trimmed = name.trimmed();
	if (trimmed.isEmpty() || d->node->properties().contains(trimmed)) {
		d->setStatus(tr("Свойство уже существует или имя пустое"), true);
		return false;
	}

	const auto primary = primaryValueMimeType(mimeTypes);
	auto actualValue = value.isValid()
		? PropertyMime::normalizeValue(value, primary)
		: PropertyMime::defaultValue(primary);


	d->node->setProperty(trimmed, actualValue);
	d->node->setPropertyMimeTypes(trimmed, mimeTypes);

	if (!d->persist()) {
		d->node->removeProperty(trimmed);
		d->rebuild();
		return false;
	}

	d->rebuild(trimmed);
	return true;
}

bool SystemRouterNodePropertiesDocument::removeProperty(const QString& name) {
	if (!d->node || !d->service) {
		return false;
	}

	const auto values = d->node->properties();
	const auto it = values.constFind(name);
	if (it == values.constEnd()) {
		return false;
	}

	const auto oldValue = it.value();
	const auto oldMimeTypes = d->node->propertyMimeTypes(name);

	if (!d->node->removeProperty(name)) {
		return false;
	}

	if (!d->persist()) {
		d->node->setProperty(name, oldValue);
		d->node->setPropertyMimeTypes(name, oldMimeTypes);
		d->rebuild(name);
		return false;
	}

	d->rebuild();
	return true;
}

bool SystemRouterNodePropertiesDocument::setPropertyValue(const QString& name,
	const QVariant& value) {
	if (!d->node || !d->service) {
		return false;
	}

	const auto values = d->node->properties();
	const auto it = values.constFind(name);
	if (it == values.constEnd()) {
		return false;
	}

	const auto oldValue = it.value();
	if (!d->node->setProperty(name, value)) {
		return false;
	}

	if (!d->persist()) {
		d->node->setProperty(name, oldValue);
		d->rebuild(name);
		return false;
	}

	return true;
}

bool SystemRouterNodePropertiesDocument::setPropertyMimeTypes(const QString& name,
	const QStringList& mimeTypes) {
	if (!d->node || !d->service || !d->node->properties().contains(name)) {
		return false;
	}

	const auto oldMimeTypes = d->node->propertyMimeTypes(name);
	const auto oldValue = d->node->properties().value(name);
	if (!d->node->setPropertyMimeTypes(name, mimeTypes)) {
		return false;
	}


	if (!d->persist()) {
		d->node->setPropertyMimeTypes(name, oldMimeTypes);
		d->node->setProperty(name, oldValue);
		d->rebuild(name);
		return false;
	}

	// Редактор значения зависит от основного mime-типа: перестраиваем список.
	d->rebuild(name);
	return true;
}

void SystemRouterNodePropertiesDocument::refresh() {
	if (!d->service) {
		return;
	}

	d->loadNode();
}

bool SystemRouterNodePropertiesDocument::save() {
	// Изменения сохраняются сразу при редактировании.
	return true;
}

void SystemRouterNodePropertiesDocument::onContextAttached() {
	if (!d->service) {
		return;
	}

	if (!d->node) {
		const auto id = variable(QStringLiteral("nodeId"));
		if (id.isValid() && !id.isNull()) {
			d->nodeId = id;
			d->loadNode();
		}
	}
	else if (!hasVariable(QStringLiteral("nodeId"))) {
		setVariable(QStringLiteral("nodeId"), d->nodeId);
	}

	if (title().isEmpty() && d->node) {
		setTitle(tr("Параметры: %1").arg(d->node->name()));
	}
}
