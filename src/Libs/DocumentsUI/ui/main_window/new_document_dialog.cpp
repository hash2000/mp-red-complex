#include "Libs/DocumentsUI/ui/main_window/new_document_dialog.h"
#include "Libs/BaseWidgets/properties/properties_list_widget.h"
#include "Libs/BaseWidgets/properties/property_descriptor_dialog.h"
#include "Libs/BaseWidgets/properties/tab_color_editor.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/documents/i_document_tags.h"
#include "Libs/EngineAbstractions/services/services_registry.h"
#include "Libs/DocumentsUI/scripting/widgets/i_document_metadata.h"
#include "Libs/DocumentsUI/scripting/widgets/widget_registry.h"
#include "Libs/DocumentsUI/themes/document_tab_theme.h"
#include "Libs/Resources/resources.h"

#include <QAbstractItemView>
#include <QAction>
#include <QActionGroup>
#include <QColor>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QToolButton>
#include <QUuid>
#include <QVBoxLayout>

#include <algorithm>
#include <limits>
#include <optional>

namespace {
/// Роль элемента списка: xtype зарегистрированного типа.
constexpr int kTypeXtypeRole = Qt::UserRole + 1;

/// Редактор значения переменной по mime-типу.
PropertyType propertyTypeForMime(const QString& mimeType) {
	return PropertyMime::editorType(mimeType);
}

bool isIntegerMime(const QString& mimeType) {
	return PropertyMime::isInteger(mimeType);
}

/// Значение переменной по умолчанию для mime-типа.
QVariant defaultValueForMime(const QString& mimeType) {
	return PropertyMime::defaultValue(mimeType);
}

/// Приводит значение из контекста к типу, который ожидает редактор.
QVariant normalizeValue(const QVariant& value, const QString& mimeType) {
	return PropertyMime::normalizeValue(value, mimeType);
}

/// Ограничения редактора числа: целые и дробные значения.
void applyNumberLimits(PropertyData& property, const QString& mimeType) {
	PropertyMime::applyNumberLimits(property, mimeType);
}

/// Приводит набор mime-типов к непустому списку без пустых значений
/// и дубликатов; пустой набор означает обычный текст.
QStringList normalizedMimeTypes(const QStringList& mimeTypes) {
	QStringList result;
	for (const auto& raw : mimeTypes) {
		const auto mime = raw.trimmed();
		if (mime.isEmpty() || result.contains(mime, Qt::CaseInsensitive)) {
			continue;
		}

		result.append(mime);
	}

	if (result.isEmpty()) {
		result.append(QString::fromLatin1(DocumentVariableMime::kText));
	}

	return result;
}

/// Основной mime-тип переменной: служебные пометки не определяют редактор.
QString primaryMimeType(const QStringList& mimeTypes) {
	return PropertyMime::primaryValueMimeType(mimeTypes);
}

/// Тема приложения: из неё берутся стандартные глифы вкладок по типу.
DocumentTabTheme loadTheme(const std::shared_ptr<CommandContext>& context) {
	auto* controller = context ? context->commandController() : nullptr;
	auto* resources = controller ? controller->resources() : nullptr;
	if (!resources) {
		return DocumentTabTheme();
	}

	const auto themeDir = resources->Directories.get(QStringLiteral("path.theme"));
	if (!themeDir) {
		return DocumentTabTheme();
	}

	return DocumentTabTheme::loadFromThemeDirectory(themeDir->absolutePath());
}
} // namespace

class NewDocumentDialog::Private {
public:
	/// Параметр документа: описание переменной и признак обязательности.
	struct VariableEntry {
		DocumentVariable variable;
		bool required = false;
	};

	NewDocumentDialog* q = nullptr;
	WidgetRegistry* registry = nullptr;
	std::shared_ptr<CommandContext> context;
	/// Оформление вкладок из темы: стандартный глиф выбранного типа.
	DocumentTabTheme theme;

	QLineEdit* searchEdit = nullptr;
	QToolButton* filterButton = nullptr;
	QComboBox* tagCombo = nullptr;
	IDocumentTags* tagsService = nullptr;
	QAction* classFilterAction = nullptr;
	QAction* variableFilterAction = nullptr;
	QAction* containsMatchAction = nullptr;
	QAction* exactMatchAction = nullptr;
	SearchField searchField = SearchField::ClassOrXtype;
	SearchMatch searchMatch = SearchMatch::Contains;
	QStringList requiredTags;
	QListWidget* typeList = nullptr;

	QLabel* classNameValue = nullptr;
	QLabel* xtypeValue = nullptr;
	QLabel* singletoneValue = nullptr;

	QLineEdit* nameEdit = nullptr;
	QToolButton* nameRandomButton = nullptr;
	QLabel* nameHint = nullptr;
	QLineEdit* glyphEdit = nullptr;
	QLineEdit* titleEdit = nullptr;
	/// Цвет вкладки нового документа (необязателен: иначе цвет из темы).
	TabColorEditor* colorEditor = nullptr;

	QToolButton* addVariableButton = nullptr;
	QToolButton* removeVariableButton = nullptr;
	QToolButton* mimeButton = nullptr;
	QComboBox* variableSelector = nullptr;
	PropertiesListWidget* variablesList = nullptr;
	QDialogButtonBox* buttons = nullptr;

	/// Параметры выбранного типа: обязательные из метаданных и добавленные вручную.
	QList<VariableEntry> variableEntries;
	/// Текущие значения параметров.
	QVariantMap documentVariables;
	/// Значения, заданные до выбора типа (например, путь перетаскиваемого
	/// файла): заменяют значение переменной из контекста.
	QVariantMap presetVariables;

	void setupUi(NewDocumentDialog* q);
	void fillTypes();
	void fillDocumentVariables();
	void addDocumentVariable();
	void removeSelectedDocumentVariable();
	void editSelectedDocumentVariableMime();
	void rebuildVariablesList();
	void refreshVariableSelector(const QString& preferred = QString());
	void updateVariableActions();
	bool hasDocumentVariable(const QString& name) const;
	/// Начальное значение переменной: заранее заданное, иначе из контекста.
	QVariant initialValue(const DocumentVariable& variable) const;
	PropertyData propertyDataFor(const DocumentVariable& variable, const QVariant& value) const;
	std::optional<DocumentVariable> requestDocumentVariable();
	void applyFilter(const QString& text);
	void updateFilterHint();
	void updateDetails();
	void updateAcceptState();
	void randomizeName();
	void selectType(QListWidgetItem* item);
	void acceptDialog(NewDocumentDialog* q);
	QVariantMap variables() const;
	std::optional<WidgetTypeHandler> currentType() const;
};

void NewDocumentDialog::Private::setupUi(NewDocumentDialog* q) {
	q->setObjectName(QStringLiteral("NewDocumentDialog"));
	q->setWindowTitle(NewDocumentDialog::tr("Новый документ"));
	q->resize(920, 560);
	q->setSizeGripEnabled(true);

	auto* root = new QVBoxLayout(q);
	root->setContentsMargins(10, 10, 10, 10);
	root->setSpacing(8);

	auto* splitter = new QSplitter(Qt::Horizontal, q);
	splitter->setChildrenCollapsible(false);

	// -------------------------------------------------------- левая часть
	auto* left = new QWidget(splitter);
	auto* leftLayout = new QVBoxLayout(left);
	leftLayout->setContentsMargins(0, 0, 0, 0);
	leftLayout->setSpacing(6);

	searchEdit = new QLineEdit(left);
	searchEdit->setObjectName(QStringLiteral("NewDocumentDialogSearch"));
	searchEdit->setPlaceholderText(
		NewDocumentDialog::tr("Поиск по классу, xtype или переменной документа..."));
	searchEdit->setClearButtonEnabled(true);

	filterButton = new QToolButton(left);
	filterButton->setObjectName(QStringLiteral("NewDocumentDialogFilterButton"));
	filterButton->setText(QStringLiteral("⚙"));
	filterButton->setToolTip(NewDocumentDialog::tr("Фильтр поиска"));
	filterButton->setAccessibleName(NewDocumentDialog::tr("Фильтр поиска"));
	filterButton->setPopupMode(QToolButton::InstantPopup);
	filterButton->setAutoRaise(true);

	auto* filterMenu = new QMenu(filterButton);
	auto* fieldGroup = new QActionGroup(filterMenu);
	fieldGroup->setExclusive(true);
	classFilterAction = filterMenu->addAction(NewDocumentDialog::tr("Класс / xtype"));
	classFilterAction->setObjectName(QStringLiteral("NewDocumentDialogFilterClass"));
	classFilterAction->setCheckable(true);
	classFilterAction->setChecked(true);
	fieldGroup->addAction(classFilterAction);
	variableFilterAction = filterMenu->addAction(
		NewDocumentDialog::tr("Переменные документа"));
	variableFilterAction->setObjectName(QStringLiteral("NewDocumentDialogFilterVariable"));
	variableFilterAction->setCheckable(true);
	fieldGroup->addAction(variableFilterAction);
	filterMenu->addSeparator();

	auto* matchGroup = new QActionGroup(filterMenu);
	matchGroup->setExclusive(true);
	containsMatchAction = filterMenu->addAction(
		NewDocumentDialog::tr("По вхождению"));
	containsMatchAction->setObjectName(QStringLiteral("NewDocumentDialogMatchContains"));
	containsMatchAction->setCheckable(true);
	containsMatchAction->setChecked(true);
	matchGroup->addAction(containsMatchAction);
	exactMatchAction = filterMenu->addAction(
		NewDocumentDialog::tr("По точному совпадению"));
	exactMatchAction->setObjectName(QStringLiteral("NewDocumentDialogMatchExact"));
	exactMatchAction->setCheckable(true);
	matchGroup->addAction(exactMatchAction);
	filterButton->setMenu(filterMenu);

	auto* searchRow = new QHBoxLayout;
	searchRow->setContentsMargins(0, 0, 0, 0);
	searchRow->setSpacing(4);
	searchRow->addWidget(searchEdit, 1);
	searchRow->addWidget(filterButton, 0);

	// Фильтр по тегам: список берётся из базы documents. Теги сопоставлены
	// классу документа, поэтому фильтр не зависит от xtype.
	tagCombo = new QComboBox(left);
	tagCombo->setObjectName(QStringLiteral("NewDocumentDialogTagFilter"));
	tagCombo->addItem(NewDocumentDialog::tr("Все теги"), QString());
	if (context) {
		auto* controller = context->commandController();
		auto* services = controller ? controller->services() : nullptr;
		tagsService = services ? services->get<IDocumentTags>() : nullptr;
	}
	if (tagsService) {
		for (const auto& tag : tagsService->availableTags()) {
			tagCombo->addItem(tag, tag);
		}
	}
	tagCombo->setToolTip(NewDocumentDialog::tr(
		"Показывать только документы с выбранным тегом (база documents)"));

	typeList = new QListWidget(left);
	typeList->setObjectName(QStringLiteral("NewDocumentDialogTypes"));
	typeList->setSelectionMode(QAbstractItemView::SingleSelection);
	typeList->setAlternatingRowColors(true);
	typeList->setUniformItemSizes(true);

	leftLayout->addLayout(searchRow);
	leftLayout->addWidget(tagCombo);
	leftLayout->addWidget(typeList, 1);

	// -------------------------------------------------------- правая часть
	auto* right = new QWidget(splitter);
	auto* rightLayout = new QVBoxLayout(right);
	rightLayout->setContentsMargins(0, 0, 0, 0);
	rightLayout->setSpacing(8);

	// Сведения о выбранном типе.
	auto* infoGroup = new QGroupBox(NewDocumentDialog::tr("Тип документа"), right);
	auto* infoForm = new QFormLayout(infoGroup);
	infoForm->setLabelAlignment(Qt::AlignRight);

	classNameValue = new QLabel(infoGroup);
	classNameValue->setTextInteractionFlags(Qt::TextSelectableByMouse);
	classNameValue->setWordWrap(true);
	xtypeValue = new QLabel(infoGroup);
	xtypeValue->setTextInteractionFlags(Qt::TextSelectableByMouse);
	singletoneValue = new QLabel(infoGroup);

	infoForm->addRow(NewDocumentDialog::tr("Класс:"), classNameValue);
	infoForm->addRow(NewDocumentDialog::tr("xtype:"), xtypeValue);
	infoForm->addRow(NewDocumentDialog::tr("Синглтон:"), singletoneValue);

	// Параметры создания.
	auto* paramsGroup = new QGroupBox(NewDocumentDialog::tr("Параметры создания"), right);
	auto* paramsForm = new QFormLayout(paramsGroup);
	paramsForm->setLabelAlignment(Qt::AlignRight);

	auto* nameRow = new QWidget(paramsGroup);
	auto* nameLayout = new QHBoxLayout(nameRow);
	nameLayout->setContentsMargins(0, 0, 0, 0);
	nameLayout->setSpacing(6);

	nameEdit = new QLineEdit(nameRow);
	nameEdit->setObjectName(QStringLiteral("NewDocumentDialogName"));
	nameRandomButton = new QToolButton(nameRow);
	nameRandomButton->setObjectName(QStringLiteral("NewDocumentDialogRandomName"));
	nameRandomButton->setText(NewDocumentDialog::tr("GUID"));
	nameRandomButton->setToolTip(NewDocumentDialog::tr("Случайное имя (GUID)"));
	nameLayout->addWidget(nameEdit, 1);
	nameLayout->addWidget(nameRandomButton);

	nameHint = new QLabel(paramsGroup);
	nameHint->setWordWrap(true);

	glyphEdit = new QLineEdit(paramsGroup);
	glyphEdit->setObjectName(QStringLiteral("NewDocumentDialogGlyph"));
	glyphEdit->setMaxLength(4);
	titleEdit = new QLineEdit(paramsGroup);
	titleEdit->setObjectName(QStringLiteral("NewDocumentDialogTitle"));
	colorEditor = new TabColorEditor(paramsGroup);
	colorEditor->setObjectName(QStringLiteral("NewDocumentDialogColor"));
	colorEditor->setDialogTitle(NewDocumentDialog::tr("Цвет вкладки"));
	colorEditor->setToolTip(NewDocumentDialog::tr(
		"Цвет вкладки нового документа; пусто — цвет из темы"));

	paramsForm->addRow(NewDocumentDialog::tr("Имя:"), nameRow);
	paramsForm->addRow(QString(), nameHint);
	paramsForm->addRow(NewDocumentDialog::tr("Значок:"), glyphEdit);
	paramsForm->addRow(NewDocumentDialog::tr("Заголовок:"), titleEdit);
	paramsForm->addRow(NewDocumentDialog::tr("Цвет вкладки:"), colorEditor);

	// Параметры документа: обязательные переменные типа и добавленные вручную.
	// Редактор значения выбирается по основному mime-типу переменной.
	auto* variablesTools = new QHBoxLayout;
	variablesTools->setContentsMargins(0, 0, 0, 0);
	variablesTools->setSpacing(4);

	addVariableButton = new QToolButton(right);
	addVariableButton->setObjectName(QStringLiteral("NewDocumentDialogAddVariable"));
	addVariableButton->setText(QStringLiteral("+"));
	addVariableButton->setToolTip(NewDocumentDialog::tr("Добавить параметр"));
	removeVariableButton = new QToolButton(right);
	removeVariableButton->setObjectName(QStringLiteral("NewDocumentDialogRemoveVariable"));
	removeVariableButton->setText(QStringLiteral("−"));
	removeVariableButton->setToolTip(NewDocumentDialog::tr("Удалить выбранный параметр"));
	removeVariableButton->setEnabled(false);
	mimeButton = new QToolButton(right);
	mimeButton->setObjectName(QStringLiteral("NewDocumentDialogEditVariableMime"));
	mimeButton->setText(NewDocumentDialog::tr("Mime-типы…"));
	mimeButton->setToolTip(NewDocumentDialog::tr("Изменить набор mime-типов параметра"));
	mimeButton->setEnabled(false);

	variableSelector = new QComboBox(right);
	variableSelector->setObjectName(QStringLiteral("NewDocumentDialogVariableSelector"));
	variableSelector->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

	variablesTools->addWidget(addVariableButton);
	variablesTools->addWidget(removeVariableButton);
	variablesTools->addWidget(variableSelector, 1);
	variablesTools->addWidget(mimeButton);

	variablesList = new PropertiesListWidget(right);
	variablesList->setObjectName(QStringLiteral("NewDocumentDialogVariables"));
	variablesList->setHeaderTitle(NewDocumentDialog::tr("Переменные документа"));

	rightLayout->addWidget(infoGroup);
	rightLayout->addWidget(paramsGroup);
	rightLayout->addLayout(variablesTools);
	rightLayout->addWidget(variablesList, 1);

	splitter->addWidget(left);
	splitter->addWidget(right);
	splitter->setStretchFactor(0, 0);
	splitter->setStretchFactor(1, 1);
	splitter->setSizes({ 340, 560 });

	root->addWidget(splitter, 1);

	buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, q);
	root->addWidget(buttons);

	QObject::connect(searchEdit, &QLineEdit::textChanged, q, [this](const QString& text) {
		applyFilter(text);
	});
	QObject::connect(tagCombo, &QComboBox::currentIndexChanged, q, [this](int) {
		applyFilter(searchEdit->text());
	});
	QObject::connect(classFilterAction, &QAction::triggered, q, [this] {
		searchField = SearchField::ClassOrXtype;
		updateFilterHint();
		applyFilter(searchEdit->text());
	});
	QObject::connect(variableFilterAction, &QAction::triggered, q, [this] {
		searchField = SearchField::DocumentVariable;
		updateFilterHint();
		applyFilter(searchEdit->text());
	});
	QObject::connect(containsMatchAction, &QAction::triggered, q, [this] {
		searchMatch = SearchMatch::Contains;
		updateFilterHint();
		applyFilter(searchEdit->text());
	});
	QObject::connect(exactMatchAction, &QAction::triggered, q, [this] {
		searchMatch = SearchMatch::Exact;
		updateFilterHint();
		applyFilter(searchEdit->text());
	});
	QObject::connect(typeList, &QListWidget::currentItemChanged, q,
		[this](QListWidgetItem* current, QListWidgetItem*) {
			selectType(current);
		});
	// Двойной щелчок по типу — то же, что кнопка «ОК»: документ выбирается
	// сразу, без перехода к кнопке.
	QObject::connect(typeList, &QListWidget::itemDoubleClicked, q,
		[this, q](QListWidgetItem* item) {
			if (!item) {
				return;
			}
			typeList->setCurrentItem(item);
			acceptDialog(q);
		});
	QObject::connect(nameEdit, &QLineEdit::textChanged, q, [this](const QString&) {
		updateAcceptState();
	});
	QObject::connect(nameRandomButton, &QToolButton::clicked, q, [this] {
		randomizeName();
	});
	QObject::connect(addVariableButton, &QToolButton::clicked, q, [this] {
		addDocumentVariable();
	});
	QObject::connect(removeVariableButton, &QToolButton::clicked, q, [this] {
		removeSelectedDocumentVariable();
	});
	QObject::connect(mimeButton, &QToolButton::clicked, q, [this] {
		editSelectedDocumentVariableMime();
	});
	QObject::connect(variableSelector, &QComboBox::currentIndexChanged, q, [this](int) {
		updateVariableActions();
	});
	QObject::connect(variablesList, &PropertiesListWidget::propertyChanged, q,
		[this](const QString& id, const QVariant& value) {
			documentVariables.insert(id, value);
		});
	QObject::connect(buttons, &QDialogButtonBox::accepted, q, [this, q] {
		acceptDialog(q);
	});
	QObject::connect(buttons, &QDialogButtonBox::rejected, q, &QDialog::reject);

	fillTypes();
	updateFilterHint();
	updateDetails();
}

void NewDocumentDialog::Private::fillTypes() {
	typeList->clear();
	if (!registry) {
		return;
	}

	// Список документов сортируется по классу, а не по xtype: класс —
	// постоянное имя типа, xtype остаётся псевдонимом.
	auto types = registry->types();
	std::sort(types.begin(), types.end(), [](const auto& left, const auto& right) {
		const int byClass = QString::localeAwareCompare(left.className, right.className);
		return byClass != 0 ? byClass < 0 : left.xtype < right.xtype;
	});

	for (const auto& type : types) {
		const QString label = QStringLiteral("(%1) %2").arg(type.xtype,
			type.className);
		// Глиф типа из темы — первым символом, перед скобками с xtype.
		const QString glyph = theme.glyphFor(type.className, type.xtype);
		auto* item = new QListWidgetItem(
			glyph.isEmpty() ? label : QStringLiteral("%1 %2").arg(glyph, label),
			typeList);
		item->setData(kTypeXtypeRole, type.xtype);
		item->setToolTip(type.title);
	}

	if (typeList->count() > 0) {
		// Первую строку выбираем без сигнала: иначе updateDetails() отработает
		// дважды (из currentItemChanged и из setupUi), и список переменных
		// будет построен и тут же перестроен.
		const QSignalBlocker blocker(typeList);
		typeList->setCurrentRow(0);
	}
}

void NewDocumentDialog::Private::fillDocumentVariables() {
	variableEntries.clear();
	documentVariables.clear();

	QList<PropertyData> properties;
	const auto type = currentType();
	const auto* metadata = (type && registry)
		? registry->documentMetadata(type->xtype) : nullptr;

	if (metadata) {
		for (auto variable : metadata->variables()) {
			if (variable.name.isEmpty() || hasDocumentVariable(variable.name)) {
				continue;
			}

			variable.mimeTypes = normalizedMimeTypes(variable.mimeTypes);
			variableEntries.append(VariableEntry{ variable, /*required*/ true });
			const auto value = initialValue(variable);
			documentVariables.insert(variable.name, value);
			properties.append(propertyDataFor(variable, value));
		}
	}

	variablesList->setProperties(properties);
	refreshVariableSelector();
}

QVariant NewDocumentDialog::Private::initialValue(const DocumentVariable& variable) const {
	const auto mimeType = primaryMimeType(variable.mimeTypes);
	if (presetVariables.contains(variable.name)) {
		return normalizeValue(presetVariables.value(variable.name), mimeType);
	}

	const auto contextValue = context ? context->variable(variable.name) : QVariant();
	return normalizeValue(contextValue, mimeType);
}

bool NewDocumentDialog::Private::hasDocumentVariable(const QString& name) const {
	return std::any_of(variableEntries.cbegin(), variableEntries.cend(),
		[&name](const VariableEntry& entry) {
			return entry.variable.name == name;
		});
}

PropertyData NewDocumentDialog::Private::propertyDataFor(const DocumentVariable& variable,
	const QVariant& value) const {
	const auto mimeTypes = normalizedMimeTypes(variable.mimeTypes);
	const auto mimeType = primaryMimeType(mimeTypes);
	const auto propertyType = propertyTypeForMime(mimeType);

	PropertyData property;
	property.id = variable.name;
	property.label = variable.name;
	property.type = propertyType;
	property.value = value;
	property.defaultValue = defaultValueForMime(mimeType);
	property.tooltip = NewDocumentDialog::tr("Mime-типы: %1")
		.arg(mimeTypes.join(QStringLiteral(", ")));

	if (propertyType == PropertyType::PathFile) {
		property.fileFilter = NewDocumentDialog::tr("Все файлы (*.*)");
	}
	else if (propertyType == PropertyType::Number) {
		applyNumberLimits(property, mimeType);
	}

	return property;
}

void NewDocumentDialog::Private::rebuildVariablesList() {
	QList<PropertyData> properties;
	for (const auto& entry : variableEntries) {
		const auto name = entry.variable.name;
		auto value = documentVariables.value(name);
		value = normalizeValue(value, primaryMimeType(entry.variable.mimeTypes));
		documentVariables.insert(name, value);
		properties.append(propertyDataFor(entry.variable, value));
	}

	variablesList->setProperties(properties);
}

void NewDocumentDialog::Private::refreshVariableSelector(const QString& preferred) {
	if (!variableSelector) {
		return;
	}

	const auto current = preferred.isEmpty()
		? variableSelector->currentData().toString()
		: preferred;
	const QSignalBlocker blocker(variableSelector);
	variableSelector->clear();
	for (const auto& entry : variableEntries) {
		variableSelector->addItem(entry.variable.name, entry.variable.name);
	}

	int index = variableSelector->findData(current);
	if (index < 0 && variableSelector->count() > 0) {
		index = 0;
	}
	variableSelector->setCurrentIndex(index);
	updateVariableActions();
}

void NewDocumentDialog::Private::updateVariableActions() {
	if (!removeVariableButton || !mimeButton || !variableSelector) {
		return;
	}

	const auto name = variableSelector->currentData().toString();
	bool removable = false;
	bool hasVariable = false;
	for (const auto& entry : variableEntries) {
		if (entry.variable.name == name) {
			hasVariable = true;
			removable = !entry.required;
			break;
		}
	}

	removeVariableButton->setEnabled(removable);
	mimeButton->setEnabled(hasVariable);
}

void NewDocumentDialog::Private::addDocumentVariable() {
	auto variable = requestDocumentVariable();
	if (!variable) {
		return;
	}

	variable->mimeTypes = normalizedMimeTypes(variable->mimeTypes);
	variableEntries.append(VariableEntry{ *variable, /*required*/ false });
	const auto value = initialValue(*variable);
	documentVariables.insert(variable->name, value);
	variablesList->addProperty(propertyDataFor(*variable, value));
	refreshVariableSelector(variable->name);
}

void NewDocumentDialog::Private::editSelectedDocumentVariableMime() {
	if (!variableSelector) {
		return;
	}

	const auto name = variableSelector->currentData().toString();
	if (name.isEmpty()) {
		return;
	}

	for (auto& entry : variableEntries) {
		if (entry.variable.name != name) {
			continue;
		}

		const auto descriptor = PropertyDescriptorDialog::request(q,
			NewDocumentDialog::tr("Mime-типы параметра"), name, entry.variable.mimeTypes,
			/*nameEditable*/ false);
		if (!descriptor) {
			return;
		}

		entry.variable.mimeTypes = normalizedMimeTypes(descriptor->mimeTypes);
		rebuildVariablesList();
		return;
	}
}

void NewDocumentDialog::Private::removeSelectedDocumentVariable() {
	if (!variableSelector) {
		return;
	}

	const auto name = variableSelector->currentData().toString();
	if (name.isEmpty()) {
		return;
	}

	for (int index = 0; index < variableEntries.size(); index++) {
		if (variableEntries.at(index).variable.name != name) {
			continue;
		}
		if (variableEntries.at(index).required) {
			return;
		}
		variableEntries.removeAt(index);
		break;
	}

	documentVariables.remove(name);
	variablesList->removeProperty(name);
	refreshVariableSelector();
}

std::optional<DocumentVariable> NewDocumentDialog::Private::requestDocumentVariable() {
	const auto descriptor = PropertyDescriptorDialog::request(q,
		NewDocumentDialog::tr("Добавить параметр"), QString(), QStringList(),
		/*nameEditable*/ true, QStringList(),
		[this](const QString& name) {
			return !hasDocumentVariable(name);
		});
	if (!descriptor) {
		return std::nullopt;
	}

	return DocumentVariable{ descriptor->name, descriptor->mimeTypes };
}

void NewDocumentDialog::Private::updateFilterHint() {
	if (!filterButton) {
		return;
	}

	const auto field = searchField == SearchField::DocumentVariable
		? NewDocumentDialog::tr("переменные документа")
		: NewDocumentDialog::tr("класс / xtype");
	const auto match = searchMatch == SearchMatch::Exact
		? NewDocumentDialog::tr("точное совпадение")
		: NewDocumentDialog::tr("по вхождению");
	filterButton->setToolTip(NewDocumentDialog::tr("Фильтр поиска: %1, %2")
		.arg(field, match));
}

void NewDocumentDialog::Private::applyFilter(const QString& text) {
	const auto query = text.trimmed();
	const bool exact = searchMatch == SearchMatch::Exact;
	const bool byVariable = searchField == SearchField::DocumentVariable;
	QStringList activeTags = requiredTags;
	if (tagCombo) {
		const auto selectedTag = tagCombo->currentData().toString();
		if (!selectedTag.isEmpty() && !activeTags.contains(selectedTag)) {
			activeTags.append(selectedTag);
		}
	}

	auto* current = typeList->currentItem();
	bool currentVisible = false;
	QListWidgetItem* firstVisible = nullptr;

	for (int row = 0; row < typeList->count(); row++) {
		auto* item = typeList->item(row);
		const auto xtype = item->data(kTypeXtypeRole).toString();
		const auto info = registry ? registry->typeInfo(xtype) : std::nullopt;
		const auto className = info ? info->className : QString();

		bool match = true;
		if (!query.isEmpty()) {
			if (byVariable) {
				match = false;
				const auto* metadata = registry
					? registry->documentMetadata(xtype) : nullptr;
				if (metadata) {
					for (const auto& variable : metadata->variables()) {
						const int comparison = QString::compare(variable.name, query,
							Qt::CaseInsensitive);
						const bool variableMatches = exact
							? comparison == 0
							: variable.name.contains(query, Qt::CaseInsensitive);
						if (variableMatches) {
							match = true;
							break;
						}
					}
				}
			}
			else if (exact) {
				match = xtype.compare(query, Qt::CaseInsensitive) == 0
					|| className.compare(query, Qt::CaseInsensitive) == 0;
			}
			else {
				match = xtype.contains(query, Qt::CaseInsensitive)
					|| className.contains(query, Qt::CaseInsensitive);
			}
		}

		// Фильтр по тегам: класс должен иметь все выбранные теги. Если база
		// недоступна, тег не скрывает документы — фильтр просто не работает.
		if (match && tagsService && !activeTags.isEmpty()) {
			const auto classTags = tagsService->tagsForClass(className);
			for (const auto& tag : activeTags) {
				if (!classTags.contains(tag, Qt::CaseInsensitive)) {
					match = false;
					break;
				}
			}
		}

		item->setHidden(!match);

		if (!match) {
			continue;
		}
		if (!firstVisible) {
			firstVisible = item;
		}
		if (item == current) {
			currentVisible = true;
		}
	}

	if (currentVisible) {
		return;
	}

	typeList->setCurrentItem(firstVisible);
	if (!firstVisible) {
		updateDetails();
	}
}

void NewDocumentDialog::Private::selectType(QListWidgetItem* item) {
	Q_UNUSED(item);
	updateDetails();
}

void NewDocumentDialog::Private::updateDetails() {
	const auto type = currentType();
	const bool has = type.has_value();

	classNameValue->setText(has ? type->className : QStringLiteral("—"));
	xtypeValue->setText(has ? type->xtype : QStringLiteral("—"));
	singletoneValue->setText(has
		? (type->singletone ? NewDocumentDialog::tr("Да") : NewDocumentDialog::tr("Нет"))
		: QStringLiteral("—"));

	nameEdit->setEnabled(has && !type->singletone);
	nameRandomButton->setEnabled(has && !type->singletone);
	glyphEdit->setEnabled(has);
	titleEdit->setEnabled(has);
	colorEditor->setEnabled(has);

	if (!has) {
		nameEdit->clear();
		glyphEdit->clear();
		titleEdit->clear();
		colorEditor->setColor(QColor());
		nameHint->clear();
		fillDocumentVariables();
		updateAcceptState();
		return;
	}

	if (type->singletone) {
		nameEdit->setText(type->xtype);
		nameHint->setText(NewDocumentDialog::tr("Синглтон: имя всегда равно xtype"));
	}
	else {
		nameEdit->setText(QUuid::createUuid().toString(QUuid::WithoutBraces));
		nameHint->setText(NewDocumentDialog::tr("Уникальное имя документа (id)"));
	}

	glyphEdit->setText(theme.glyphFor(type->className, type->xtype));
	titleEdit->setText(type->title.isEmpty() ? type->xtype : type->title);
	fillDocumentVariables();
	updateAcceptState();
}

void NewDocumentDialog::Private::updateAcceptState() {
	if (!buttons) {
		return;
	}

	auto* ok = buttons->button(QDialogButtonBox::Ok);
	if (!ok) {
		return;
	}

	const auto type = currentType();
	const bool hasName = type
		&& (type->singletone || !nameEdit->text().trimmed().isEmpty());
	ok->setEnabled(type.has_value() && hasName);
}

void NewDocumentDialog::Private::randomizeName() {
	const auto type = currentType();
	if (!type || type->singletone) {
		return;
	}

	nameEdit->setText(QUuid::createUuid().toString(QUuid::WithoutBraces));
	nameEdit->setFocus(Qt::OtherFocusReason);
	nameEdit->selectAll();
}

void NewDocumentDialog::Private::acceptDialog(NewDocumentDialog* q) {
	const auto type = currentType();
	if (!type) {
		return;
	}

	if (!type->singletone) {
		const auto name = nameEdit->text().trimmed();
		if (name.isEmpty()) {
			return;
		}
		nameEdit->setText(name);
	}

	const auto title = titleEdit->text().trimmed();
	titleEdit->setText(title.isEmpty() ? type->xtype : title);
	q->accept();
}

QVariantMap NewDocumentDialog::Private::variables() const {
	QVariantMap result = documentVariables;

	// Цвет вкладки — переменная контекста нового документа (`color`):
	// документ читает её при привязке контекста, пустое значение означает
	// «взять цвет из темы».
	if (colorEditor && colorEditor->color().isValid()) {
		result.insert(QStringLiteral("color"), colorEditor->color());
	}

	return result;
}

std::optional<WidgetTypeHandler> NewDocumentDialog::Private::currentType() const {
	auto* item = typeList->currentItem();
	if (!item || !registry) {
		return std::nullopt;
	}

	return registry->typeInfo(item->data(kTypeXtypeRole).toString());
}

NewDocumentDialog::NewDocumentDialog(WidgetRegistry* registry,
	const std::shared_ptr<CommandContext>& context, QWidget* parent)
	: QDialog(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	d->registry = registry;
	d->context = context;
	d->theme = loadTheme(context);
	d->setupUi(this);
	d->searchEdit->setFocus(Qt::OtherFocusReason);
}

NewDocumentDialog::~NewDocumentDialog() = default;

void NewDocumentDialog::setSearchFilter(SearchField field, SearchMatch match,
	const QString& text) {
	d->searchField = field;
	d->searchMatch = match;

	{
		const QSignalBlocker blocker(d->searchEdit);
		d->searchEdit->setText(text);
	}
	{
		const QSignalBlocker blocker(d->classFilterAction);
		d->classFilterAction->setChecked(field == SearchField::ClassOrXtype);
	}
	{
		const QSignalBlocker blocker(d->variableFilterAction);
		d->variableFilterAction->setChecked(field == SearchField::DocumentVariable);
	}
	{
		const QSignalBlocker blocker(d->containsMatchAction);
		d->containsMatchAction->setChecked(match == SearchMatch::Contains);
	}
	{
		const QSignalBlocker blocker(d->exactMatchAction);
		d->exactMatchAction->setChecked(match == SearchMatch::Exact);
	}

	d->updateFilterHint();
	d->applyFilter(text);
}

void NewDocumentDialog::setVariableValues(const QVariantMap& values) {
	d->presetVariables = values;

	// Значения читаются при перестроении списка переменных выбранного типа,
	// поэтому заполненные заранее переменные видны сразу.
	d->fillDocumentVariables();
}

NewDocumentDialog::SearchField NewDocumentDialog::searchField() const {
	return d->searchField;
}

NewDocumentDialog::SearchMatch NewDocumentDialog::searchMatch() const {
	return d->searchMatch;
}

QString NewDocumentDialog::searchText() const {
	return d->searchEdit->text();
}

void NewDocumentDialog::setTagFilter(const QStringList& tags) {
	d->requiredTags = tags;
	if (!d->tagCombo) {
		return;
	}

	const auto first = tags.isEmpty() ? QString() : tags.first();
	const int index = first.isEmpty() ? 0 : d->tagCombo->findData(first);
	if (!first.isEmpty() && index < 0) {
		// База не знает тег (например, миграция ещё не применялась): не
		// скрываем все документы из-за отсутствующего фильтра.
		d->requiredTags.clear();
	}
	{
		const QSignalBlocker blocker(d->tagCombo);
		d->tagCombo->setCurrentIndex(index >= 0 ? index : 0);
	}
	// Программный фильтр (например, buffer-editor для fetch-api) — часть
	// условия выбора: пользователь не должен случайно его снять.
	d->tagCombo->setEnabled(tags.isEmpty());

	d->applyFilter(d->searchEdit->text());
}

QStringList NewDocumentDialog::tagFilter() const {
	return d->requiredTags;
}

QString NewDocumentDialog::documentType() const {
	const auto type = d->currentType();
	return type ? type->xtype : QString();
}

QString NewDocumentDialog::documentName() const {
	const auto type = d->currentType();
	if (type && type->singletone) {
		return type->xtype;
	}

	return d->nameEdit->text().trimmed();
}

QString NewDocumentDialog::documentTitle() const {
	const auto title = d->titleEdit->text().trimmed();
	if (!title.isEmpty()) {
		return title;
	}

	const auto type = d->currentType();
	return type ? type->xtype : QString();
}

QString NewDocumentDialog::documentGlyph() const {
	return d->glyphEdit->text().trimmed();
}

QColor NewDocumentDialog::documentColor() const {
	return d->colorEditor ? d->colorEditor->color() : QColor();
}

bool NewDocumentDialog::isSingletone() const {
	const auto type = d->currentType();
	return type && type->singletone;
}

QVariantMap NewDocumentDialog::variables() const {
	return d->variables();
}

QMap<QString, QStringList> NewDocumentDialog::variableMimeTypes() const {
	QMap<QString, QStringList> result;
	for (const auto& entry : d->variableEntries) {
		result.insert(entry.variable.name, entry.variable.mimeTypes);
	}

	return result;
}
