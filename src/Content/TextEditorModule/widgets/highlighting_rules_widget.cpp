#include "Content/TextEditorModule/widgets/highlighting_rules_widget.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_theme.h"
#include "Libs/BaseWidgets/editor/highlights/highlighter.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"

#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace {

/// Колонки таблицы правил.
enum RuleColumn {
	TypeColumn = 0,
	PatternColumn = 1,
	EndColumn = 2,
	StyleColumn = 3,
	PriorityColumn = 4,
	OptionsColumn = 5,
	ColumnCount = 6,
};

const QString kRuleTypePattern = QStringLiteral("pattern");
const QString kRuleTypeBlock = QStringLiteral("block");

QStringList optionNames() {
	return { QStringLiteral("caseInsensitive"), QStringLiteral("multiline"),
		QStringLiteral("dotMatchesEverything") };
}

} // namespace

class HighlightingRulesWidget::Private {
public:
	Private(HighlightingRulesWidget* parent) : q(parent) {}
	HighlightingRulesWidget* q;

	LanguageService* languages = nullptr;
	HighlightLanguageSpec spec;
	bool applying = false;
	bool modified = false;
	QString currentId;

	QListWidget* languageList = nullptr;
	QLineEdit* idEdit = nullptr;
	QLineEdit* nameEdit = nullptr;
	QLineEdit* mimeEdit = nullptr;
	QLineEdit* extensionsEdit = nullptr;
	QComboBox* handlerCombo = nullptr;
	QComboBox* foldModeCombo = nullptr;
	QTableWidget* rules = nullptr;
	QPlainTextEdit* preview = nullptr;
	Highlighter* previewHighlighter = nullptr;
	QLabel* status = nullptr;
	QPushButton* saveButton = nullptr;
	QPushButton* deleteButton = nullptr;

	void setupUi();
	void reloadList(const QString& selectId = QString());
	void loadSpec(const HighlightLanguageSpec& value);
	void fillForm();
	void readForm();
	void addRuleRow(const HighlightRuleSpec& rule);
	void removeSelectedRules();
	void moveSelectedRule(int delta);
	void markModified(bool value = true);
	void updatePreview();
	void setStatus(const QString& message, bool error);
	QString uniqueId(const QString& base) const;
};

void HighlightingRulesWidget::Private::setupUi() {
	auto* mainLayout = new QHBoxLayout(q);
	mainLayout->setContentsMargins(0, 0, 0, 0);

	auto* splitter = new QSplitter(Qt::Horizontal, q);

	// Слева — список языков и действия с ними.
	auto* left = new QWidget(splitter);
	auto* leftLayout = new QVBoxLayout(left);
	leftLayout->setContentsMargins(8, 8, 8, 8);

	auto* listTitle = new QLabel(HighlightingRulesWidget::tr("Языки и правила"), left);
	listTitle->setObjectName(QStringLiteral("HighlightingRulesListTitle"));
	leftLayout->addWidget(listTitle);

	languageList = new QListWidget(left);
	languageList->setObjectName(QStringLiteral("HighlightingRulesLanguageList"));
	leftLayout->addWidget(languageList, 1);

	auto* listButtons = new QHBoxLayout();
	auto* addButton = new QPushButton(HighlightingRulesWidget::tr("Добавить"), left);
	addButton->setObjectName(QStringLiteral("HighlightingRulesAddButton"));
	auto* copyButton = new QPushButton(HighlightingRulesWidget::tr("Копировать"), left);
	copyButton->setObjectName(QStringLiteral("HighlightingRulesCopyButton"));
	listButtons->addWidget(addButton);
	listButtons->addWidget(copyButton);
	leftLayout->addLayout(listButtons);

	deleteButton = new QPushButton(HighlightingRulesWidget::tr("Удалить язык"), left);
	deleteButton->setObjectName(QStringLiteral("HighlightingRulesDeleteButton"));
	leftLayout->addWidget(deleteButton);

	// Справа — описание языка, правила и предпросмотр.
	auto* right = new QWidget(splitter);
	auto* rightLayout = new QVBoxLayout(right);
	rightLayout->setContentsMargins(8, 8, 8, 8);

	auto* form = new QFormLayout();

	idEdit = new QLineEdit(right);
	idEdit->setObjectName(QStringLiteral("HighlightingRulesIdEdit"));
	idEdit->setToolTip(HighlightingRulesWidget::tr(
		"Идентификатор языка: по нему правила находят файл и другие языки"));
	form->addRow(HighlightingRulesWidget::tr("Идентификатор:"), idEdit);

	nameEdit = new QLineEdit(right);
	nameEdit->setObjectName(QStringLiteral("HighlightingRulesNameEdit"));
	form->addRow(HighlightingRulesWidget::tr("Название:"), nameEdit);

	mimeEdit = new QLineEdit(right);
	mimeEdit->setObjectName(QStringLiteral("HighlightingRulesMimeEdit"));
	form->addRow(HighlightingRulesWidget::tr("Mime-тип:"), mimeEdit);

	extensionsEdit = new QLineEdit(right);
	extensionsEdit->setObjectName(QStringLiteral("HighlightingRulesExtensionsEdit"));
	extensionsEdit->setToolTip(HighlightingRulesWidget::tr(
		"Расширения файлов через запятую, например: .log, .txt"));
	form->addRow(HighlightingRulesWidget::tr("Расширения:"), extensionsEdit);

	handlerCombo = new QComboBox(right);
	handlerCombo->setObjectName(QStringLiteral("HighlightingRulesHandlerCombo"));
	handlerCombo->setToolTip(HighlightingRulesWidget::tr(
		"В базе данных встроенные обработчики markdown и html определяются "
		"по идентификатору языка"));
	// Схема базы не хранит обработчик: он выбирается по id языка, поэтому
	// менять его вручную нельзя.
	handlerCombo->setEnabled(false);
	handlerCombo->addItem(HighlightingRulesWidget::tr("Простые правила"),
		QStringLiteral("simple"));
	handlerCombo->addItem(HighlightingRulesWidget::tr("Markdown"), QStringLiteral("markdown"));
	handlerCombo->addItem(HighlightingRulesWidget::tr("HTML"), QStringLiteral("html"));
	form->addRow(HighlightingRulesWidget::tr("Обработчик:"), handlerCombo);

	foldModeCombo = new QComboBox(right);
	foldModeCombo->setObjectName(QStringLiteral("HighlightingRulesFoldModeCombo"));
	foldModeCombo->setToolTip(HighlightingRulesWidget::tr(
		"Как искать сворачиваемые блоки: по правилам начала/конца, "
		"по отступам, скобкам, XML-тегам или ограждениям Markdown"));
	foldModeCombo->addItem(HighlightingRulesWidget::tr("Нет"), QStringLiteral("none"));
	foldModeCombo->addItem(HighlightingRulesWidget::tr("Правила начала/конца"),
		QStringLiteral("rules"));
	foldModeCombo->addItem(HighlightingRulesWidget::tr("Отступы"), QStringLiteral("indent"));
	foldModeCombo->addItem(HighlightingRulesWidget::tr("Скобки"), QStringLiteral("brackets"));
	foldModeCombo->addItem(HighlightingRulesWidget::tr("XML-теги"), QStringLiteral("xml"));
	foldModeCombo->addItem(HighlightingRulesWidget::tr("Markdown-блоки"),
		QStringLiteral("fences"));
	foldModeCombo->addItem(HighlightingRulesWidget::tr("Правила и скобки"),
		QStringLiteral("rules+brackets"));
	form->addRow(HighlightingRulesWidget::tr("Сворачивание:"), foldModeCombo);

	rightLayout->addLayout(form);

	auto* rulesTitle = new QLabel(HighlightingRulesWidget::tr("Правила"), right);
	rulesTitle->setObjectName(QStringLiteral("HighlightingRulesRulesTitle"));
	rightLayout->addWidget(rulesTitle);

	rules = new QTableWidget(0, ColumnCount, right);
	rules->setObjectName(QStringLiteral("HighlightingRulesRulesTable"));
	rules->setHorizontalHeaderLabels({
		HighlightingRulesWidget::tr("Тип"),
		HighlightingRulesWidget::tr("Шаблон / начало"),
		HighlightingRulesWidget::tr("Конец"),
		HighlightingRulesWidget::tr("Стиль"),
		HighlightingRulesWidget::tr("Приоритет"),
		HighlightingRulesWidget::tr("Опции"),
	});
	rules->horizontalHeader()->setSectionResizeMode(PatternColumn, QHeaderView::Stretch);
	rules->horizontalHeader()->setSectionResizeMode(EndColumn, QHeaderView::Stretch);
	rules->setSelectionBehavior(QAbstractItemView::SelectRows);
	rules->setSelectionMode(QAbstractItemView::ExtendedSelection);
	rightLayout->addWidget(rules, 1);

	auto* ruleButtons = new QHBoxLayout();
	auto* addRuleButton = new QPushButton(HighlightingRulesWidget::tr("Добавить правило"), right);
	addRuleButton->setObjectName(QStringLiteral("HighlightingRulesAddRuleButton"));
	auto* removeRuleButton = new QPushButton(HighlightingRulesWidget::tr("Удалить правило"), right);
	removeRuleButton->setObjectName(QStringLiteral("HighlightingRulesRemoveRuleButton"));
	auto* upButton = new QPushButton(QStringLiteral("↑"), right);
	auto* downButton = new QPushButton(QStringLiteral("↓"), right);
	ruleButtons->addWidget(addRuleButton);
	ruleButtons->addWidget(removeRuleButton);
	ruleButtons->addStretch(1);
	ruleButtons->addWidget(upButton);
	ruleButtons->addWidget(downButton);
	rightLayout->addLayout(ruleButtons);

	auto* previewTitle = new QLabel(HighlightingRulesWidget::tr(
		"Предпросмотр (обновляется после сохранения)"), right);
	previewTitle->setObjectName(QStringLiteral("HighlightingRulesPreviewTitle"));
	rightLayout->addWidget(previewTitle);

	preview = new QPlainTextEdit(right);
	preview->setObjectName(QStringLiteral("HighlightingRulesPreview"));
	preview->setReadOnly(true);
	preview->setPlainText(HighlightingRulesWidget::tr(
		"# Заголовок\n"
		"Обычный текст и **жирное** слово.\n"
		"// комментарий\n"
		"\"строка\" и 42"));
	preview->setMaximumHeight(140);
	rightLayout->addWidget(preview);

	auto* bottom = new QHBoxLayout();
	status = new QLabel(right);
	status->setObjectName(QStringLiteral("HighlightingRulesStatus"));
	status->setWordWrap(true);
	bottom->addWidget(status, 1);

	saveButton = new QPushButton(HighlightingRulesWidget::tr("Сохранить"), right);
	saveButton->setObjectName(QStringLiteral("HighlightingRulesSaveButton"));
	bottom->addWidget(saveButton);
	rightLayout->addLayout(bottom);

	splitter->addWidget(left);
	splitter->addWidget(right);
	splitter->setStretchFactor(1, 1);
	mainLayout->addWidget(splitter);

	previewHighlighter = new Highlighter(languages, preview->document());

	QObject::connect(languageList, &QListWidget::currentRowChanged, q,
		[this](int row) {
			if (applying || row < 0) {
				return;
			}

			if (modified) {
				const auto answer = QMessageBox::question(q,
					HighlightingRulesWidget::tr("Несохранённые правила"),
					HighlightingRulesWidget::tr(
						"Отменить несохранённые правки и перейти к другому языку?"));
				if (answer != QMessageBox::Yes) {
					const QSignalBlocker blocker(languageList);
					languageList->setCurrentRow(0);
					return;
				}
			}

			auto* item = languageList->item(row);
			const auto id = item ? item->data(Qt::UserRole).toString() : QString();
			if (const auto value = languages->languageSpec(id)) {
				loadSpec(*value);
			}
		});

	QObject::connect(addButton, &QPushButton::clicked, q, [this] {
		HighlightLanguageSpec value;
		value.id = uniqueId(QStringLiteral("my-language"));
		value.name = HighlightingRulesWidget::tr("Новый язык");
		value.handler = QStringLiteral("simple");
		loadSpec(value);
		languageList->setCurrentRow(-1);
		markModified();
	});

	QObject::connect(copyButton, &QPushButton::clicked, q, [this] {
		HighlightLanguageSpec value = spec;
		value.id = uniqueId(value.id + QStringLiteral("-copy"));
		value.name += HighlightingRulesWidget::tr(" (копия)");
		// Обработчик в базе выбирается по id, а копия получает новый id.
		value.handler = QStringLiteral("simple");
		loadSpec(value);
		languageList->setCurrentRow(-1);
		markModified();
	});

	QObject::connect(deleteButton, &QPushButton::clicked, q, [this] {
		if (currentId.isEmpty() || !languages->isUserLanguage(currentId)) {
			return;
		}

		const auto answer = QMessageBox::question(q,
			HighlightingRulesWidget::tr("Удаление языка"),
			HighlightingRulesWidget::tr("Удалить язык «%1»?")
				.arg(currentId));
		if (answer != QMessageBox::Yes) {
			return;
		}

		QString error;
		if (!languages->removeUserLanguage(currentId, &error)) {
			setStatus(error, true);
			return;
		}

		currentId.clear();
		reloadList();
		setStatus(HighlightingRulesWidget::tr("Язык удалён"), false);
	});

	QObject::connect(addRuleButton, &QPushButton::clicked, q, [this] {
		HighlightRuleSpec rule;
		rule.kind = kRuleTypePattern;
		rule.style = languages->theme().styleNames().value(0);
		addRuleRow(rule);
		markModified();
	});

	QObject::connect(removeRuleButton, &QPushButton::clicked, q, [this] {
		removeSelectedRules();
	});

	QObject::connect(upButton, &QPushButton::clicked, q, [this] { moveSelectedRule(-1); });
	QObject::connect(downButton, &QPushButton::clicked, q, [this] { moveSelectedRule(1); });

	QObject::connect(saveButton, &QPushButton::clicked, q, [this] {
		QString error;
		if (!q->save(&error)) {
			setStatus(error, true);
			return;
		}
	});

	QObject::connect(rules, &QTableWidget::itemChanged, q, [this] {
		markModified();
	});

	QObject::connect(idEdit, &QLineEdit::textEdited, q, [this] { markModified(); });
	QObject::connect(nameEdit, &QLineEdit::textEdited, q, [this] { markModified(); });
	QObject::connect(mimeEdit, &QLineEdit::textEdited, q, [this] { markModified(); });
	QObject::connect(extensionsEdit, &QLineEdit::textEdited, q, [this] { markModified(); });
	QObject::connect(handlerCombo, &QComboBox::currentIndexChanged, q,
		[this] { markModified(); });
	QObject::connect(foldModeCombo, &QComboBox::currentIndexChanged, q,
		[this] { markModified(); });
}

void HighlightingRulesWidget::Private::setStatus(const QString& message, bool error) {
	if (status) {
		status->setText(error ? QStringLiteral("⚠ %1").arg(message) : message);
	}

	emit q->statusMessage(message, error);
}

void HighlightingRulesWidget::Private::markModified(bool value) {
	if (applying || modified == value) {
		return;
	}

	modified = value;
	emit q->modifiedChanged(modified);
}

QString HighlightingRulesWidget::Private::uniqueId(const QString& base) const {
	auto candidate = base;
	int suffix = 2;
	while (languages->language(candidate)) {
		candidate = QStringLiteral("%1-%2").arg(base).arg(suffix++);
	}

	return candidate;
}

void HighlightingRulesWidget::Private::reloadList(const QString& selectId) {
	if (!languageList) {
		return;
	}

	const QSignalBlocker blocker(languageList);
	applying = true;
	languageList->clear();

	QList<QPair<QString, QString>> items;
	for (const auto* language : languages->languages()) {
		auto name = language->info.name.isEmpty() ? language->id() : language->info.name;
		// В базе данных все языки редактируемые, отдельной пометки не нужно.
		if (!languages->usesDefinitionProvider() && languages->isUserLanguage(language->id())) {
			name += HighlightingRulesWidget::tr("  •");
		}
		items.append({ name, language->id() });
	}

	std::sort(items.begin(), items.end(), [](const auto& left, const auto& right) {
		return left.first.localeAwareCompare(right.first) < 0;
	});

	int rowToSelect = -1;
	for (int index = 0; index < items.size(); index++) {
		auto* item = new QListWidgetItem(items.at(index).first, languageList);
		item->setData(Qt::UserRole, items.at(index).second);
		if (items.at(index).second == selectId) {
			rowToSelect = index;
		}
	}

	applying = false;
	languageList->setCurrentRow(rowToSelect);
}

void HighlightingRulesWidget::Private::loadSpec(const HighlightLanguageSpec& value) {
	spec = value;
	currentId = languages->language(spec.id) ? spec.id : QString();
	fillForm();
	markModified(false);
	updatePreview();
}

void HighlightingRulesWidget::Private::fillForm() {
	applying = true;

	idEdit->setText(spec.id);
	nameEdit->setText(spec.name);
	mimeEdit->setText(spec.mimeType);
	extensionsEdit->setText(spec.extensions.join(QStringLiteral(", ")));

	const int handlerIndex = handlerCombo->findData(spec.handler);
	handlerCombo->setCurrentIndex(handlerIndex < 0 ? 0 : handlerIndex);

	const int foldIndex = foldModeCombo->findData(spec.foldMode);
	foldModeCombo->setCurrentIndex(foldIndex < 0 ? 1 : foldIndex);

	rules->setRowCount(0);
	for (const auto& rule : spec.rules) {
		addRuleRow(rule);
	}

	// Статус и доступность удаления зависят от происхождения языка.
	const bool userLanguage = !currentId.isEmpty() && languages->isUserLanguage(currentId);
	deleteButton->setEnabled(userLanguage);
	saveButton->setEnabled(true);

	applying = false;
}

void HighlightingRulesWidget::Private::readForm() {
	spec.id = idEdit->text().trimmed().toLower();
	spec.name = nameEdit->text().trimmed();
	spec.mimeType = mimeEdit->text().trimmed();
	spec.handler = handlerCombo->currentData().toString();
	spec.foldMode = foldModeCombo->currentData().toString();

	spec.extensions.clear();
	for (const auto& part : extensionsEdit->text().split(QLatin1Char(','),
		Qt::SkipEmptyParts)) {
		const auto extension = part.trimmed();
		if (!extension.isEmpty()) {
			spec.extensions << extension;
		}
	}

	spec.rules.clear();
	for (int row = 0; row < rules->rowCount(); row++) {
		HighlightRuleSpec rule;

		const auto* typeCombo = qobject_cast<QComboBox*>(rules->cellWidget(row, TypeColumn));
		rule.kind = typeCombo ? typeCombo->currentData().toString() : kRuleTypePattern;

		if (const auto* item = rules->item(row, PatternColumn)) {
			rule.pattern = item->text();
		}
		if (rule.kind == kRuleTypeBlock) {
			rule.start = rule.pattern;
			rule.pattern.clear();
		}

		if (const auto* item = rules->item(row, EndColumn)) {
			rule.end = item->text();
		}

		const auto* styleCombo = qobject_cast<QComboBox*>(rules->cellWidget(row, StyleColumn));
		rule.style = styleCombo ? styleCombo->currentText() : QString();

		if (const auto* item = rules->item(row, PriorityColumn)) {
			rule.priority = item->text().toInt();
		}

		if (const auto* item = rules->item(row, OptionsColumn)) {
			for (const auto& option : item->text().split(QLatin1Char(','),
				Qt::SkipEmptyParts)) {
				rule.options << option.trimmed();
			}
		}

		// Признак сворачивания не редактируется в таблице, но должен
		// пережить сохранение. Старые блочные правила без свойства считаем
		// сворачиваемыми.
		if (typeCombo && typeCombo->property("fold").isValid()) {
			rule.fold = typeCombo->property("fold").toBool();
		}
		else {
			rule.fold = rule.kind == kRuleTypeBlock;
		}

		spec.rules.append(rule);
	}
}

void HighlightingRulesWidget::Private::addRuleRow(const HighlightRuleSpec& rule) {
	const int row = rules->rowCount();
	rules->insertRow(row);

	auto* typeCombo = new QComboBox(rules);
	typeCombo->addItem(HighlightingRulesWidget::tr("Выражение"), kRuleTypePattern);
	typeCombo->addItem(HighlightingRulesWidget::tr("Начало/конец"), kRuleTypeBlock);
	typeCombo->setCurrentIndex(rule.kind == kRuleTypeBlock ? 1 : 0);
	typeCombo->setProperty("fold", rule.fold);
	rules->setCellWidget(row, TypeColumn, typeCombo);

	const auto patternText = rule.kind == kRuleTypeBlock ? rule.start : rule.pattern;
	rules->setItem(row, PatternColumn, new QTableWidgetItem(patternText));
	rules->setItem(row, EndColumn, new QTableWidgetItem(rule.end));

	auto* styleCombo = new QComboBox(rules);
	styleCombo->setEditable(true);
	const auto styles = languages->theme().styleNames();
	styleCombo->addItems(styles);
	styleCombo->setCurrentText(rule.style);
	rules->setCellWidget(row, StyleColumn, styleCombo);

	rules->setItem(row, PriorityColumn, new QTableWidgetItem(QString::number(rule.priority)));
	rules->setItem(row, OptionsColumn,
		new QTableWidgetItem(rule.options.join(QStringLiteral(", "))));
}

void HighlightingRulesWidget::Private::removeSelectedRules() {
	const auto selected = rules->selectionModel()->selectedRows();
	if (selected.isEmpty()) {
		return;
	}

	QList<int> rows;
	for (const auto& index : selected) {
		rows << index.row();
	}
	std::sort(rows.begin(), rows.end(), std::greater<int>());
	for (const int row : rows) {
		rules->removeRow(row);
	}

	markModified();
}

void HighlightingRulesWidget::Private::moveSelectedRule(int delta) {
	const int row = rules->currentRow();
	const int target = row + delta;
	if (row < 0 || target < 0 || target >= rules->rowCount()) {
		return;
	}

	readForm();
	if (row < spec.rules.size() && target < spec.rules.size()) {
		spec.rules.swapItemsAt(row, target);
	}

	fillForm();
	rules->selectRow(target);
	markModified();
}

void HighlightingRulesWidget::Private::updatePreview() {
	if (!previewHighlighter) {
		return;
	}

	if (currentId.isEmpty() || !languages->language(currentId)) {
		previewHighlighter->setEnabled(false);
		return;
	}

	previewHighlighter->setEnabled(true);
	previewHighlighter->setLanguage(currentId);
	// Язык мог обновиться на месте (после сохранения): явный пересчёт
	// показывает новые правила и цвета, даже если указатель не изменился.
	previewHighlighter->rehighlight();
}

HighlightingRulesWidget::HighlightingRulesWidget(LanguageService* languages, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>(this)) {
	d->languages = languages;
	d->setupUi();
	d->reloadList();
}

HighlightingRulesWidget::~HighlightingRulesWidget() = default;

void HighlightingRulesWidget::reload() {
	if (!d->languages) {
		return;
	}

	d->reloadList(d->currentId);
}

bool HighlightingRulesWidget::save(QString* error) {
	if (!d->languages) {
		if (error) {
			*error = tr("Сервис языков недоступен");
		}
		return false;
	}

	d->readForm();
	if (!d->languages->saveUserLanguage(d->spec, error)) {
		return false;
	}

	d->currentId = d->spec.id;
	d->markModified(false);
	d->reloadList(d->currentId);
	d->fillForm();
	d->updatePreview();
	emit languageSaved(d->currentId);
	d->setStatus(tr("Сохранено: %1").arg(d->currentId), false);
	return true;
}

bool HighlightingRulesWidget::isModified() const {
	return d->modified;
}

QString HighlightingRulesWidget::currentLanguageId() const {
	return d->currentId;
}
