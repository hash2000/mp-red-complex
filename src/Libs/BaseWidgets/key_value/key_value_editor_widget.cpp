#include "Libs/BaseWidgets/key_value/key_value_editor_widget.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"

#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QTableWidget>
#include <QPushButton>
#include <QToolButton>
#include <QHeaderView>
#include <QStackedWidget>
#include <QStringList>

#include <utility>

namespace {

/// Текстовый вид пар: по строке на параметр `имя: значение`. Имя может
/// содержать точку и индексы массива — `webarray[0].webvalue`. Выключенный
/// параметр начинается с `//`, описание дописывается как `<p>...</p>`.
QString parametersText(const std::vector<KeyValueEditorWidget::Parameter>& parameters) {
	QStringList lines;
	lines.reserve(static_cast<qsizetype>(parameters.size()));
	for (const auto& parameter : parameters) {
		if (parameter.name.trimmed().isEmpty() && parameter.value.trimmed().isEmpty()) {
			continue;
		}

		QString line = parameter.isEnabled ? QString() : QStringLiteral("// ");
		line += parameter.name.trimmed();
		line += QStringLiteral(": ");
		line += parameter.value;
		if (!parameter.description.isEmpty()) {
			line += QStringLiteral(" <p>%1</p>").arg(parameter.description);
		}

		lines << line;
	}

	return lines.join(QLatin1Char('\n'));
}

/// Разбор текстового вида. Понимает `имя: значение`, необязательное описание
/// `<p>...</p>`, `//` перед выключенным параметром и строку без `:` (имя с
/// пустым значением). Пустые строки и строки `#` пропускаются.
std::vector<KeyValueEditorWidget::Parameter> parseParametersText(const QString& text) {
	std::vector<KeyValueEditorWidget::Parameter> result;
	const auto lines = text.split(QLatin1Char('\n'));
	result.reserve(static_cast<size_t>(lines.size()));
	for (auto line : lines) {
		if (line.endsWith(QLatin1Char('\r'))) {
			line.chop(1);
		}

		auto trimmed = line.trimmed();
		if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#'))) {
			continue;
		}

		KeyValueEditorWidget::Parameter parameter;
		if (trimmed.startsWith(QStringLiteral("//"))) {
			parameter.isEnabled = false;
			trimmed = trimmed.mid(2).trimmed();
		}
		else {
			parameter.isEnabled = true;
		}

		// Описание — только в конце строки, чтобы `<p>` внутри значения не
		// разрывало разбор.
		if (trimmed.endsWith(QStringLiteral("</p>"))) {
			const auto start = trimmed.lastIndexOf(QStringLiteral("<p>"));
			if (start >= 0) {
				parameter.description = trimmed
					.mid(start + 3, trimmed.size() - start - 3 - 4).trimmed();
				trimmed = trimmed.left(start).trimmed();
			}
		}

		const auto separator = trimmed.indexOf(QLatin1Char(':'));
		if (separator < 0) {
			parameter.name = trimmed;
		}
		else {
			parameter.name = trimmed.left(separator).trimmed();
			parameter.value = trimmed.mid(separator + 1).trimmed();
		}

		if (parameter.name.isEmpty()) {
			continue;
		}

		result.push_back(parameter);
	}

	return result;
}

} // namespace

class KeyValueEditorWidget::Private {
public:
	Private(KeyValueEditorWidget* parent) : q(parent) {}
	KeyValueEditorWidget* q;

	QStackedWidget* stackedWidget = nullptr;
	QTableWidget* table = nullptr;
	PagedTextEditor* textEdit = nullptr;
	QToolButton* btnToggleAll = nullptr;
	QToolButton* btnConvert = nullptr;
	QToolButton* btnRemoveRow = nullptr;
	QToolButton* btnAddRow = nullptr;

	/// Сервис подсветки текстового вида; nullptr — без подсветки.
	const LanguageService* languages = nullptr;

	/// Обработчик кнопки «+» (диалог известных значений у владельца).
	std::function<bool()> addHandler;

	/// Идёт программное изменение: сигнал changed() не отправляется.
	bool updating = false;

	void setupUi();
	void createTextEditor();
	void addRow(const QString& param = "", const QString& value = "",
		const QString& desc = "", bool isEnabled = true);
	void removeSelectedRow();
	void setTableReadOnly(bool set = true);
	std::vector<Parameter> tableParameters() const;
	/// true — сейчас показан текстовый вид, false — таблица.
	bool isTextMode() const;
	/// Параметры активного вида: из текстового редактора или из таблицы.
	std::vector<Parameter> activeParameters() const;
	/// Обновить текст по таблице при программной замене параметров.
	void syncTextFromTable();

	QToolButton* addToolButton(const QString& title, const QString& tooltip);
};

KeyValueEditorWidget::KeyValueEditorWidget(QWidget* parent)
	: d(std::make_unique<Private>(this))
	, QWidget(parent) {
	d->setupUi();
}

KeyValueEditorWidget::~KeyValueEditorWidget() = default;

void KeyValueEditorWidget::onToggleAll() {
	// Проверяем, есть ли хоть один выключенный элемент
	bool allChecked = true;
	for (int i = 0; i < d->table->rowCount(); i++) {
		if (d->table->item(i, 3)->checkState() == Qt::Unchecked) {
			allChecked = false;
			break;
		}
	}

	// Если все включены - выключаем все, иначе включаем все
	Qt::CheckState newState = allChecked ? Qt::Unchecked : Qt::Checked;

	d->updating = true;
	for (int i = 0; i < d->table->rowCount(); i++) {
		d->table->item(i, 3)->setCheckState(newState);
	}
	d->updating = false;

	emit changed();
}

void KeyValueEditorWidget::onConvert() {
	// Перевод между табличным и текстовым видом меняет представление, а не
	// содержимое: сигнал changed() отправляется один раз в конце.
	const bool previousUpdating = d->updating;
	d->updating = true;

	if (d->stackedWidget->currentIndex() == 0) {
		d->textEdit->setText(parametersText(d->tableParameters()));
		d->stackedWidget->setCurrentIndex(1);
		d->btnConvert->setText(QStringLiteral("⌗"));
	}
	else {
		// Пустые строки и строки без имени — не параметры: в таблицу они не
		// переносятся. Пустая строка-приглашение здесь тоже не создаётся:
		// иначе после перехода появлялся бы лишний пустой параметр.
		const auto parameters = parseParametersText(d->textEdit->text());
		d->table->setRowCount(0);
		for (const auto& parameter : parameters) {
			d->addRow(parameter.name, parameter.value, parameter.description,
				parameter.isEnabled);
		}

		d->stackedWidget->setCurrentIndex(0);
		d->btnConvert->setText(QStringLiteral("🖹"));
	}

	d->updating = previousUpdating;
}

void KeyValueEditorWidget::onAddRow() {
	if (d->stackedWidget->currentIndex() == 1) {
		// В текстовом виде «+» — обычная правка: новая строка формата.
		const bool previousUpdating = d->updating;
		d->updating = true;
		const auto text = d->textEdit->text();
		d->textEdit->setText(text.isEmpty()
			? QString()
			: text + QLatin1Char('\n'));
		// Курсор — в конец последней строки, сразу после добавленного
		// перевода строки.
		const int lastLine = qMax(0, d->textEdit->lineCount() - 1);
		d->textEdit->setCursorPosition(lastLine,
			static_cast<int>(d->textEdit->lineText(lastLine).size()));
		d->updating = previousUpdating;
		d->textEdit->setFocus();
		emit changed();
		return;
	}

	// В табличном виде владелец может подменить добавление диалогом
	// (например, известные заголовки FetchApi).
	if (d->addHandler && d->addHandler()) {
		emit changed();
		return;
	}

	d->addRow();
	emit changed();
}

void KeyValueEditorWidget::onRemoveSelectedRow() {
	d->removeSelectedRow();
	emit changed();
}

QToolButton* KeyValueEditorWidget::Private::addToolButton(const QString& title, const QString& tooltip) {
	auto btn = new QToolButton(q);
	btn->setText(title);
	btn->setToolTip(tooltip);
	btn->setToolButtonStyle(Qt::ToolButtonTextOnly);
	btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	return btn;
}

void KeyValueEditorWidget::Private::setupUi() {
	QHBoxLayout* mainLayout = new QHBoxLayout(q);
	mainLayout->setContentsMargins(10, 10, 10, 10);

	// --- ЛЕВАЯ ЧАСТЬ: Таблица и текстовый редактор ---
	stackedWidget = new QStackedWidget();

	// 1. Таблица
	table = new QTableWidget(0, 4);
	table->setObjectName(QStringLiteral("KeyValueTable"));
	table->setHorizontalHeaderLabels({ "Имя", "Значение", "Описание", "Вкл/Выкл" });
	table->verticalHeader()->setVisible(true);
	table->setSelectionBehavior(QAbstractItemView::SelectRows);

	stackedWidget->addWidget(table);

	// 2. Текстовый вид — тот же text-editor, что и в остальном приложении:
	// формат `имя: значение`, имя может содержать `[0]` и точки.
	createTextEditor();

	// --- ПРАВАЯ ЧАСТЬ: Кнопки ---
	QVBoxLayout* btnLayout = new QVBoxLayout();
	btnLayout->setSpacing(10);

	btnToggleAll = addToolButton("☒", "Вкл/Выкл все параметры");
	btnConvert = addToolButton("🖹", "Строковый/Табличный вид");
	btnRemoveRow = addToolButton("-", "Удалить параметр");
	btnAddRow = addToolButton("+", "Добавить параметр");

	btnToggleAll->setObjectName(QStringLiteral("KeyValueToggleAll"));
	btnConvert->setObjectName(QStringLiteral("KeyValueConvert"));
	btnRemoveRow->setObjectName(QStringLiteral("KeyValueRemove"));
	btnAddRow->setObjectName(QStringLiteral("KeyValueAdd"));

	btnLayout->addWidget(btnToggleAll);
	btnLayout->addWidget(btnConvert);
	btnLayout->addStretch();
	btnLayout->addWidget(btnAddRow);
	btnLayout->addWidget(btnRemoveRow);

	// Сборка главного layout
	mainLayout->addWidget(stackedWidget, 1);
	mainLayout->addLayout(btnLayout);

	// Подключение сигналов
	connect(btnToggleAll, &QPushButton::clicked, q, &KeyValueEditorWidget::onToggleAll);
	connect(btnConvert, &QPushButton::clicked, q, &KeyValueEditorWidget::onConvert);
	connect(btnAddRow, &QPushButton::clicked, q, &KeyValueEditorWidget::onAddRow);
	connect(btnRemoveRow, &QPushButton::clicked, q, &KeyValueEditorWidget::onRemoveSelectedRow);

	// Правка содержимого пользователем — сигнал changed(); программные
	// изменения (setParameters) его не отправляют (updating).
	connect(table, &QTableWidget::itemChanged, q,
		[this](QTableWidgetItem*) {
			if (!updating) {
				emit q->changed();
			}
		});
}

void KeyValueEditorWidget::Private::createTextEditor() {
	QString text;
	if (textEdit) {
		text = textEdit->text();
		stackedWidget->removeWidget(textEdit);
		textEdit->deleteLater();
	}

	// Текстовый вид — тот же редактор, что и документы text-editor, но
	// компактный: без номеров строк, с переносом строк.
	textEdit = new PagedTextEditor();
	textEdit->setObjectName(QStringLiteral("KeyValueTextEditor"));
	textEdit->setWordWrap(true);
	textEdit->setLineNumbersVisible(false);
	textEdit->setLanguageService(languages);
	if (languages) {
		// Обычный текст: подсвечиваются числа и строки, как раньше.
		textEdit->setHighlightingLanguage(languages->language(QStringLiteral("txt")));
	}

	const bool previousUpdating = updating;
	updating = true;
	textEdit->setText(text);
	updating = previousUpdating;
	stackedWidget->insertWidget(1, textEdit);

	// Пересоздание редактора не должно менять выбранный вид.
	if (stackedWidget->currentIndex() < 0) {
		stackedWidget->setCurrentIndex(0);
	}

	QObject::connect(textEdit, &PagedTextEditor::contentChanged, q,
		[this]() {
			if (!updating) {
				emit q->changed();
			}
		});
}

void KeyValueEditorWidget::Private::addRow(const QString& param, const QString& value,
	const QString& desc, bool isEnabled) {
	const bool previousUpdating = updating;
	updating = true;

	int row = table->rowCount();
	table->insertRow(row);

	table->setItem(row, 0, new QTableWidgetItem(param));
	table->setItem(row, 1, new QTableWidgetItem(value));
	table->setItem(row, 2, new QTableWidgetItem(desc));

	// Настройка чекбокса для 4-й колонки
	QTableWidgetItem* checkItem = new QTableWidgetItem();
	checkItem->setCheckState(isEnabled ? Qt::Checked : Qt::Unchecked);
	checkItem->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
	table->setItem(row, 3, checkItem);

	updating = previousUpdating;
}

void KeyValueEditorWidget::Private::removeSelectedRow() {
	auto selectionModel = table->selectionModel();
	auto selection = selectionModel->currentIndex();
	if (!selection.isValid()) {
		return;
	}

	const bool previousUpdating = updating;
	updating = true;
	table->removeRow(selection.row());
	selectionModel->clear();
	updating = previousUpdating;
}

std::vector<KeyValueEditorWidget::Parameter> KeyValueEditorWidget::Private::tableParameters() const {
	const auto count = table->rowCount();
	std::vector<KeyValueEditorWidget::Parameter> result;
	result.reserve(static_cast<size_t>(count));
	for (int i = 0; i < count; i++) {
		Parameter parameter;
		parameter.name = table->item(i, 0)->text();
		parameter.value = table->item(i, 1)->text();
		parameter.description = table->item(i, 2)->text();
		parameter.isEnabled = table->item(i, 3)->checkState() != Qt::Unchecked;
		result.push_back(parameter);
	}

	return result;
}

bool KeyValueEditorWidget::Private::isTextMode() const {
	return stackedWidget && stackedWidget->currentIndex() == 1;
}

std::vector<KeyValueEditorWidget::Parameter> KeyValueEditorWidget::Private::activeParameters() const {
	// Значения берутся из того вида, который сейчас редактирует пользователь:
	// иначе правки текстового режима применялись бы к запросу только после
	// перехода в таблицу.
	if (isTextMode() && textEdit) {
		return parseParametersText(textEdit->text());
	}

	return tableParameters();
}

void KeyValueEditorWidget::Private::syncTextFromTable() {
	if (!isTextMode() || !textEdit) {
		return;
	}

	const bool previousUpdating = updating;
	updating = true;
	textEdit->setText(parametersText(tableParameters()));
	updating = previousUpdating;
}

std::map<QString, QString> KeyValueEditorWidget::parametersMap(bool enabledOnly) const {
	std::map<QString, QString> result;
	for (const auto& parameter : d->activeParameters()) {
		const auto name = parameter.name.trimmed();
		if (name.isEmpty() || parameter.value.isEmpty()) {
			continue;
		}
		if (enabledOnly && !parameter.isEnabled) {
			continue;
		}

		result.emplace(name, parameter.value);
	}

	return result;
}

std::vector<KeyValueEditorWidget::Parameter> KeyValueEditorWidget::parameters() const {
	std::vector<KeyValueEditorWidget::Parameter> result;
	const auto parameters = d->activeParameters();
	result.reserve(parameters.size());
	for (const auto& param : parameters) {
		// Пустая строка в конце таблицы — место для следующего параметра,
		// а не параметр.
		if (param.name.trimmed().isEmpty() && param.value.trimmed().isEmpty()) {
			continue;
		}

		result.push_back(param);
	}

	return result;
}

void KeyValueEditorWidget::setParameters(const std::vector<KeyValueEditorWidget::Parameter>& params) {
	const bool previousUpdating = d->updating;
	d->updating = true;
	d->table->setRowCount(0);
	applyParameters(params);
	d->syncTextFromTable();
	d->updating = previousUpdating;
}

void KeyValueEditorWidget::applyParameters(const std::vector<KeyValueEditorWidget::Parameter>& params) {
	const bool previousUpdating = d->updating;
	d->updating = true;
	for (const auto& it : params) {
		d->addRow(it.name, it.value, it.description, it.isEnabled);
	}
	d->syncTextFromTable();
	d->updating = previousUpdating;
}

void KeyValueEditorWidget::addParameter(const Parameter& parameter) {
	applyParameters({ parameter });
}

void KeyValueEditorWidget::setReadonly(bool set) {
	d->btnToggleAll->setDisabled(set);
	d->btnRemoveRow->setDisabled(set);
	d->btnAddRow->setDisabled(set);
	d->textEdit->setReadOnly(set);
	d->setTableReadOnly(set);
}

void KeyValueEditorWidget::setLanguageService(const LanguageService* service) {
	if (d->languages == service) {
		return;
	}

	d->languages = service;
	d->createTextEditor();
}

void KeyValueEditorWidget::setAddHandler(std::function<bool()> handler) {
	d->addHandler = std::move(handler);
}

void KeyValueEditorWidget::Private::setTableReadOnly(bool set) {
	if (set) {
		// Запрещаем редактирование через UI (двойной клик, клавиши)
		table->setEditTriggers(QAbstractItemView::NoEditTriggers);

		// Для всех элементов устанавливаем read-only флаги
		for (int i = 0; i < table->rowCount(); i++) {
			for (int j = 0; j < table->columnCount(); j++) {
				QTableWidgetItem* item = table->item(i, j);
				if (item) {
					// Qt::ItemIsSelectable - позволяет выделять для копирования
					// Qt::ItemIsEnabled - отображает элемент нормально
					// БЕЗ Qt::ItemIsEditable - запрещает редактирование
					// БЕЗ Qt::ItemIsUserCheckable - запрещает клики по чекбоксу
					item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
				}
			}
		}
	}
	else {
		// Восстанавливаем возможность редактирования
		table->setEditTriggers(QAbstractItemView::DoubleClicked |
			QAbstractItemView::EditKeyPressed |
			QAbstractItemView::AnyKeyPressed);

		for (int i = 0; i < table->rowCount(); i++) {
			for (int j = 0; j < table->columnCount(); j++) {
				QTableWidgetItem* item = table->item(i, j);
				if (item) {
					if (j == 3) { // Колонка чекбоксов
						// Возвращаем возможность кликать по чекбоксу
						item->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
					}
					else {
						// Возвращаем возможность редактирования
						item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled | Qt::ItemIsEditable);
					}
				}
			}
		}
	}
}
