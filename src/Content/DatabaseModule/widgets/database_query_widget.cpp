#include "Content/DatabaseModule/widgets/database_query_widget.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Content/DatabaseModule/widgets/database_query_widget/database_query_copy_dialog.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"

#include <QAction>
#include <QClipboard>
#include <QGuiApplication>
#include <QHeaderView>
#include <QItemSelection>
#include <QItemSelectionModel>
#include <QLabel>
#include <QMap>
#include <QMenu>
#include <QMouseEvent>
#include <QSet>
#include <QSplitter>
#include <QStyle>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVector>
#include <QVBoxLayout>

#include <algorithm>

namespace {
constexpr int kDefaultColumnWidth = 160;
constexpr int kMinimumColumnWidth = 40;

/// Таблица результата с сохранением выделения при правом щелчке.
///
/// Обычный QTableWidget при правом щелчке может сбросить множественное
/// выделение. Здесь правый щелчок внутри уже выделенной области ничего не
/// меняет (меню откроется по customContextMenuRequested), а вне неё выбирает
/// ячейку под указателем.
class DatabaseQueryTable final : public QTableWidget {
public:
	explicit DatabaseQueryTable(QWidget* parent = nullptr)
		: QTableWidget(parent) {
	}

protected:
	void mousePressEvent(QMouseEvent* event) override {
		if (event->button() == Qt::RightButton) {
			const QModelIndex index = indexAt(event->position().toPoint());
			if (index.isValid() && (!selectionModel()
				|| !selectionModel()->isSelected(index))) {
				clearSelection();
				setCurrentCell(index.row(), index.column());
			}
			event->accept();
			return;
		}

		QTableWidget::mousePressEvent(event);
	}
};

QString typeName(SQLiteColumnType type) {
	switch (type) {
	case SQLiteColumnType::Integer:
		return DatabaseQueryWidget::tr("целое число");
	case SQLiteColumnType::Real:
		return DatabaseQueryWidget::tr("вещественное число");
	case SQLiteColumnType::Text:
		return DatabaseQueryWidget::tr("текст");
	case SQLiteColumnType::Blob:
		return DatabaseQueryWidget::tr("двоичные данные");
	case SQLiteColumnType::Null:
		return QStringLiteral("NULL");
	case SQLiteColumnType::Unknown:
	default:
		return DatabaseQueryWidget::tr("тип не определён");
	}
}

QString canonicalTypeName(SQLiteColumnType type) {
	switch (type) {
	case SQLiteColumnType::Integer:
		return QStringLiteral("INTEGER");
	case SQLiteColumnType::Real:
		return QStringLiteral("REAL");
	case SQLiteColumnType::Text:
		return QStringLiteral("TEXT");
	case SQLiteColumnType::Blob:
		return QStringLiteral("BLOB");
	case SQLiteColumnType::Null:
		return QStringLiteral("NULL");
	case SQLiteColumnType::Unknown:
	default:
		return QStringLiteral("ANY");
	}
}

QString columnToolTip(const SQLiteColumn& column) {
	QString declared = column.declaredType.trimmed();
	if (declared.isEmpty()) {
		declared = canonicalTypeName(column.type);
	}
	return DatabaseQueryWidget::tr("Столбец «%1»\nТип: %2 (%3)")
		.arg(column.name, declared, typeName(column.type));
}

QString displayValue(const QVariant& value) {
	if (!value.isValid() || value.isNull()) {
		return QStringLiteral("NULL");
	}
	if (value.metaType().id() == QMetaType::QByteArray) {
		return DatabaseQueryWidget::tr("<BLOB, %1 байт>")
			.arg(value.toByteArray().size());
	}
	return value.toString();
}

QString valueToolTip(const QVariant& value) {
	if (!value.isValid() || value.isNull()) {
		return QStringLiteral("NULL");
	}
	if (value.metaType().id() == QMetaType::QByteArray) {
		const QByteArray bytes = value.toByteArray();
		constexpr int kTooltipBytes = 128;
		QString hex = QString::fromLatin1(bytes.left(kTooltipBytes).toHex(' '));
		if (bytes.size() > kTooltipBytes) {
			hex += QStringLiteral(" …");
		}
		return DatabaseQueryWidget::tr("Двоичные данные, %1 байт:\n%2")
			.arg(bytes.size()).arg(hex);
	}

	return value.toString();
}

struct HeaderState {
	QList<int> widths;
	QList<int> visual;
};

bool captureHeaderState(QHeaderView* header, int count, HeaderState& state) {
	if (!header || count <= 0) {
		return false;
	}
	state.widths.clear();
	state.visual.clear();
	state.widths.reserve(count);
	state.visual.reserve(count);
	for (int logical = 0; logical < count; logical++) {
		state.widths.append(header->sectionSize(logical));
		state.visual.append(header->visualIndex(logical));
	}
	return true;
}
} // namespace

struct DatabaseQueryWidget::Private {
	DatabaseQueryWidget* q = nullptr;
	DatabasesService* databases = nullptr;
	QSplitter* splitter = nullptr;
	PagedTextEditor* editor = nullptr;
	QTableWidget* table = nullptr;
	QLabel* statusLabel = nullptr;

	QString selectedKey;
	QString lastError;
	int lastRows = 0;
	QList<SQLiteColumn> columns;

	/// Опорные столбец и строка для Shift-выделения заголовками.
	int columnAnchor = -1;
	int rowAnchor = -1;
	/// Модификаторы левого нажатия на заголовок: sectionClicked не передаёт
	/// их, а Shift/Ctrl нужны для диапазона и добавления.
	Qt::KeyboardModifiers headerClickModifiers = Qt::NoModifier;
	bool headerClickFromLeftButton = false;
	/// Выделение на момент нажатия: Ctrl-щелчок добавляет к нему, а не к
	/// состоянию, которое мог изменить обработчик заголовка.
	QItemSelection headerPressSelection;
	int headerPressLogical = -1;
	Qt::Orientation headerPressOrientation = Qt::Horizontal;
	bool headerPressTargetSelected = false;

	void buildUi();
	void setStatus(const QString& message, bool error);
	bool fail(const QString& message);
	void resetHeaderLayout();
	void restoreHeaderLayout(const HeaderState& state);
	void fillTable(const SQLiteSchemaReader& schema,
		const QList<QVector<QVariant>>& rows);

	void onColumnHeaderClicked(int logical);
	void onRowHeaderClicked(int logical);
	void selectColumnFromHeader(int logical, Qt::KeyboardModifiers modifiers,
		const QItemSelection& baseline, bool wasSelected);
	void selectRowFromHeader(int logical, Qt::KeyboardModifiers modifiers,
		const QItemSelection& baseline, bool wasSelected);
	void applyColumnSelection(const QList<int>& columns, QItemSelectionModel::SelectionFlags flags);
	void applyRowSelection(const QList<int>& rows, QItemSelectionModel::SelectionFlags flags);
	QList<int> selectedColumnsInVisualOrder() const;
	bool hasDataSelection() const;
	QString headerText(int column) const;
	void showSelectionMenu(const QPoint& globalPos);
	void showHeaderMenu(QHeaderView* header, Qt::Orientation orientation,
		const QPoint& position);
	void copyColumnNames();
};

void DatabaseQueryWidget::Private::buildUi() {
	auto* root = new QVBoxLayout(q);
	root->setContentsMargins(0, 0, 0, 0);
	root->setSpacing(0);

	splitter = new QSplitter(Qt::Vertical, q);
	splitter->setObjectName(QStringLiteral("DatabaseQuerySplitter"));
	splitter->setChildrenCollapsible(false);

	editor = new PagedTextEditor(splitter);
	editor->setObjectName(QStringLiteral("DatabaseQueryEditor"));
	editor->setPlaceholderText(DatabaseQueryWidget::tr(
		"Введите SQL-запрос и нажмите F5"));
	editor->setLineNumbersVisible(true);

	table = new DatabaseQueryTable(splitter);
	table->setObjectName(QStringLiteral("DatabaseQueryResult"));
	table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	// Щелчок по ячейке выделяет ячейку; строки и столбцы выделяются
	// заголовками (см. eventFilter и sectionClicked ниже).
	table->setSelectionBehavior(QAbstractItemView::SelectItems);
	table->setSelectionMode(QAbstractItemView::ExtendedSelection);
	table->setSortingEnabled(false);
	table->setWordWrap(false);
	table->setColumnCount(0);
	table->setRowCount(0);
	table->setTextElideMode(Qt::ElideRight);
	table->setContextMenuPolicy(Qt::CustomContextMenu);

	auto* header = table->horizontalHeader();
	header->setObjectName(QStringLiteral("DatabaseQueryResultHeader"));
	header->setSectionsMovable(true);
	header->setSectionsClickable(true);
	header->setHighlightSections(false);
	header->setStretchLastSection(false);
	header->setSectionResizeMode(QHeaderView::Interactive);
	header->setDefaultSectionSize(kDefaultColumnWidth);
	header->setMinimumSectionSize(kMinimumColumnWidth);
	header->setSortIndicatorShown(false);
	header->setContextMenuPolicy(Qt::CustomContextMenu);

	auto* rowHeader = table->verticalHeader();
	rowHeader->setObjectName(QStringLiteral("DatabaseQueryResultRowHeader"));
	rowHeader->setSectionsClickable(true);
	rowHeader->setHighlightSections(false);
	rowHeader->setContextMenuPolicy(Qt::CustomContextMenu);

	// Модификаторы нажатия заголовка запоминаем событийным фильтром:
	// QHeaderView::sectionClicked их не передаёт.
	header->installEventFilter(q);
	header->viewport()->installEventFilter(q);
	rowHeader->installEventFilter(q);
	rowHeader->viewport()->installEventFilter(q);

	QObject::connect(header, &QHeaderView::sectionClicked, q,
		[this](int logical) {
			onColumnHeaderClicked(logical);
		});
	QObject::connect(rowHeader, &QHeaderView::sectionClicked, q,
		[this](int logical) {
			onRowHeaderClicked(logical);
		});
	QObject::connect(header, &QWidget::customContextMenuRequested, q,
		[this, header](const QPoint& position) {
			showHeaderMenu(header, Qt::Horizontal, position);
		});
	QObject::connect(rowHeader, &QWidget::customContextMenuRequested, q,
		[this, rowHeader](const QPoint& position) {
			showHeaderMenu(rowHeader, Qt::Vertical, position);
		});
	QObject::connect(table, &QWidget::customContextMenuRequested, q,
		[this](const QPoint& position) {
			showSelectionMenu(table->viewport()->mapToGlobal(position));
		});

	splitter->addWidget(editor);
	splitter->addWidget(table);
	splitter->setStretchFactor(0, 3);
	splitter->setStretchFactor(1, 2);
	splitter->setSizes(QList<int>{ 300, 240 });

	root->addWidget(splitter, 1);

	statusLabel = new QLabel(q);
	statusLabel->setObjectName(QStringLiteral("DatabaseQueryStatus"));
	statusLabel->setContentsMargins(6, 2, 6, 2);
	statusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
	root->addWidget(statusLabel, 0);
	setStatus(DatabaseQueryWidget::tr("Готово"), false);
}

void DatabaseQueryWidget::Private::setStatus(const QString& message, bool error) {
	if (!statusLabel) {
		return;
	}

	statusLabel->setText(message);
	statusLabel->setToolTip(message);
	statusLabel->setProperty("state", error ? QStringLiteral("error")
		: QStringLiteral("normal"));
	statusLabel->style()->unpolish(statusLabel);
	statusLabel->style()->polish(statusLabel);
}

bool DatabaseQueryWidget::Private::fail(const QString& message) {
	lastError = message;
	setStatus(DatabaseQueryWidget::tr("Ошибка: %1").arg(message), true);
	emit q->executed(false, 0, message);
	return false;
}

void DatabaseQueryWidget::Private::resetHeaderLayout() {
	if (!table) {
		return;
	}
	auto* header = table->horizontalHeader();
	const int count = table->columnCount();
	// Логический порядок — исходный порядок столбцов запроса.
	for (int logical = 0; logical < count; logical++) {
		const int current = header->visualIndex(logical);
		if (current != logical) {
			header->moveSection(current, logical);
		}
	}
	for (int section = 0; section < count; section++) {
		header->resizeSection(section, kDefaultColumnWidth);
	}
}

void DatabaseQueryWidget::Private::restoreHeaderLayout(const HeaderState& state) {
	if (!table) {
		return;
	}
	auto* header = table->horizontalHeader();
	const int count = table->columnCount();
	if (state.widths.size() != count || state.visual.size() != count) {
		resetHeaderLayout();
		return;
	}

	for (int logical = 0; logical < count; logical++) {
		header->resizeSection(logical, qMax(kMinimumColumnWidth, state.widths.at(logical)));
	}

	// Восстанавливаем визуальный порядок по сохранённому соответствию
	// «логический столбец → видимая позиция».
	for (int desiredVisual = 0; desiredVisual < count; desiredVisual++) {
		int logical = -1;
		for (int candidate = 0; candidate < count; candidate++) {
			if (state.visual.at(candidate) == desiredVisual) {
				logical = candidate;
				break;
			}
		}
		if (logical < 0) {
			continue;
		}
		const int current = header->visualIndex(logical);
		if (current != desiredVisual) {
			header->moveSection(current, desiredVisual);
		}
	}
}

void DatabaseQueryWidget::Private::fillTable(const SQLiteSchemaReader& schema,
	const QList<QVector<QVariant>>& rows) {
	columnAnchor = -1;
	rowAnchor = -1;
	headerClickModifiers = Qt::NoModifier;
	headerClickFromLeftButton = false;
	headerPressSelection.clear();
	headerPressLogical = -1;
	headerPressTargetSelected = false;

	table->setUpdatesEnabled(false);
	table->setRowCount(0);
	table->setColumnCount(schema.columnCount());
	for (int column = 0; column < schema.columnCount(); column++) {
		const SQLiteColumn info = schema.column(column);
		const QString title = QStringLiteral("%1 %2")
			.arg(DatabaseQueryWidget::typeGlyph(info.type), info.name);
		auto* item = new QTableWidgetItem(title);
		item->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);
		item->setToolTip(columnToolTip(info));
		table->setHorizontalHeaderItem(column, item);
	}

	table->setRowCount(rows.size());
	for (int row = 0; row < rows.size(); row++) {
		const auto& values = rows.at(row);
		for (int column = 0; column < schema.columnCount(); column++) {
			const QVariant value = column < values.size() ? values.at(column) : QVariant();
			auto* item = new QTableWidgetItem(displayValue(value));
			// Выравнивание текста во всех столбцах — по левому краю, включая
			// числовые: это просмотр значений, а не финансовый отчёт.
			item->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);
			item->setData(Qt::UserRole, value);
			item->setToolTip(valueToolTip(value));
			table->setItem(row, column, item);
		}
	}
	columns = schema.columns();
	table->setUpdatesEnabled(true);
}

void DatabaseQueryWidget::Private::applyColumnSelection(const QList<int>& columns,
	QItemSelectionModel::SelectionFlags flags) {
	auto* model = table->selectionModel();
	if (!model || table->rowCount() <= 0 || columns.isEmpty()) {
		return;
	}

	QItemSelection selection;
	for (const int column : columns) {
		if (column < 0 || column >= table->columnCount()) {
			continue;
		}
		selection.select(table->model()->index(0, column),
			table->model()->index(table->rowCount() - 1, column));
	}
	if (!selection.isEmpty()) {
		model->select(selection, flags);
	}
}

void DatabaseQueryWidget::Private::applyRowSelection(const QList<int>& rows,
	QItemSelectionModel::SelectionFlags flags) {
	auto* model = table->selectionModel();
	if (!model || table->columnCount() <= 0 || rows.isEmpty()) {
		return;
	}

	QItemSelection selection;
	for (const int row : rows) {
		if (row < 0 || row >= table->rowCount()) {
			continue;
		}
		selection.select(table->model()->index(row, 0),
			table->model()->index(row, table->columnCount() - 1));
	}
	if (!selection.isEmpty()) {
		model->select(selection, flags);
	}
}

void DatabaseQueryWidget::Private::selectColumnFromHeader(int logical,
	Qt::KeyboardModifiers modifiers, const QItemSelection& baseline,
	bool wasSelected) {
	auto* model = table->selectionModel();
	auto* header = table->horizontalHeader();
	if (!model || !header || logical < 0 || logical >= table->columnCount()) {
		return;
	}

	const bool add = modifiers.testFlag(Qt::ControlModifier);
	const bool extend = modifiers.testFlag(Qt::ShiftModifier);

	if (!add) {
		QList<int> columns;
		if (extend) {
			const int anchor = columnAnchor >= 0 ? columnAnchor : logical;
			const int first = header->visualIndex(anchor);
			const int last = header->visualIndex(logical);
			if (first >= 0 && last >= 0) {
				for (int visual = qMin(first, last); visual <= qMax(first, last);
					visual++) {
					const int column = header->logicalIndex(visual);
					if (column >= 0) {
						columns.append(column);
					}
				}
			}
		}
		else {
			columns.append(logical);
		}
		applyColumnSelection(columns, QItemSelectionModel::ClearAndSelect);
	}
	else {
		// Ctrl добавляет к выделению, которое было до нажатия: восстановление
		// baseline отменяет возможную реакцию самого заголовка на клик.
		model->select(baseline, QItemSelectionModel::ClearAndSelect);
		if (extend) {
			const int anchor = columnAnchor >= 0 ? columnAnchor : logical;
			const int first = header->visualIndex(anchor);
			const int last = header->visualIndex(logical);
			QList<int> columns;
			if (first >= 0 && last >= 0) {
				for (int visual = qMin(first, last); visual <= qMax(first, last);
					visual++) {
					const int column = header->logicalIndex(visual);
					if (column >= 0) {
						columns.append(column);
					}
				}
			}
			applyColumnSelection(columns, QItemSelectionModel::Select);
		}
		else {
			applyColumnSelection({ logical }, wasSelected
				? QItemSelectionModel::Deselect : QItemSelectionModel::Select);
		}
	}

	columnAnchor = extend ? (columnAnchor >= 0 ? columnAnchor : logical) : logical;
	rowAnchor = -1;
}

void DatabaseQueryWidget::Private::selectRowFromHeader(int logical,
	Qt::KeyboardModifiers modifiers, const QItemSelection& baseline,
	bool wasSelected) {
	auto* model = table->selectionModel();
	if (!model || logical < 0 || logical >= table->rowCount()) {
		return;
	}

	const bool add = modifiers.testFlag(Qt::ControlModifier);
	const bool extend = modifiers.testFlag(Qt::ShiftModifier);

	if (!add) {
		QList<int> rows;
		if (extend) {
			const int anchor = rowAnchor >= 0 ? rowAnchor : logical;
			for (int row = qMin(anchor, logical); row <= qMax(anchor, logical);
				row++) {
				rows.append(row);
			}
		}
		else {
			rows.append(logical);
		}
		applyRowSelection(rows, QItemSelectionModel::ClearAndSelect);
	}
	else {
		model->select(baseline, QItemSelectionModel::ClearAndSelect);
		if (extend) {
			const int anchor = rowAnchor >= 0 ? rowAnchor : logical;
			QList<int> rows;
			for (int row = qMin(anchor, logical); row <= qMax(anchor, logical);
				row++) {
				rows.append(row);
			}
			applyRowSelection(rows, QItemSelectionModel::Select);
		}
		else {
			applyRowSelection({ logical }, wasSelected
				? QItemSelectionModel::Deselect : QItemSelectionModel::Select);
		}
	}

	rowAnchor = extend ? (rowAnchor >= 0 ? rowAnchor : logical) : logical;
	columnAnchor = -1;
}

void DatabaseQueryWidget::Private::onColumnHeaderClicked(int logical) {
	if (!headerClickFromLeftButton
		|| headerPressOrientation != Qt::Horizontal) {
		headerClickFromLeftButton = false;
		headerClickModifiers = Qt::NoModifier;
		return;
	}

	const Qt::KeyboardModifiers modifiers = headerClickModifiers;
	const QItemSelection baseline = headerPressSelection;
	const bool wasSelected = headerPressLogical == logical
		? headerPressTargetSelected : false;
	headerClickFromLeftButton = false;
	headerClickModifiers = Qt::NoModifier;
	headerPressSelection.clear();
	headerPressLogical = -1;
	headerPressTargetSelected = false;

	selectColumnFromHeader(logical, modifiers, baseline, wasSelected);
}

void DatabaseQueryWidget::Private::onRowHeaderClicked(int logical) {
	if (!headerClickFromLeftButton || headerPressOrientation != Qt::Vertical) {
		headerClickFromLeftButton = false;
		headerClickModifiers = Qt::NoModifier;
		return;
	}

	const Qt::KeyboardModifiers modifiers = headerClickModifiers;
	const QItemSelection baseline = headerPressSelection;
	const bool wasSelected = headerPressLogical == logical
		? headerPressTargetSelected : false;
	headerClickFromLeftButton = false;
	headerClickModifiers = Qt::NoModifier;
	headerPressSelection.clear();
	headerPressLogical = -1;
	headerPressTargetSelected = false;

	selectRowFromHeader(logical, modifiers, baseline, wasSelected);
}

QList<int> DatabaseQueryWidget::Private::selectedColumnsInVisualOrder() const {
	QSet<int> selected;
	auto* model = table->selectionModel();
	if (model) {
		for (const QModelIndex& index : model->selectedIndexes()) {
			selected.insert(index.column());
		}
	}

	QList<int> result = selected.values();
	auto* header = table->horizontalHeader();
	std::sort(result.begin(), result.end(), [header](int left, int right) {
		return header->visualIndex(left) < header->visualIndex(right);
	});
	return result;
}

bool DatabaseQueryWidget::Private::hasDataSelection() const {
	auto* model = table->selectionModel();
	return table->rowCount() > 0 && table->columnCount() > 0
		&& model && model->hasSelection();
}

QString DatabaseQueryWidget::Private::headerText(int column) const {
	if (const auto* item = table->horizontalHeaderItem(column)) {
		return item->text();
	}
	return table->model() ? table->model()->headerData(column, Qt::Horizontal)
		.toString() : QString();
}

void DatabaseQueryWidget::Private::copyColumnNames() {
	QGuiApplication::clipboard()->setText(
		q->selectedColumnNames(QStringLiteral("\t")));
}

void DatabaseQueryWidget::Private::showSelectionMenu(const QPoint& globalPos) {
	QMenu menu(q);
	menu.setObjectName(QStringLiteral("DatabaseQuerySelectionMenu"));

	auto* copyNames = menu.addAction(
		DatabaseQueryWidget::tr("Копировать наименование столбцов"));
	copyNames->setObjectName(
		QStringLiteral("DatabaseQueryCopyColumnNamesAction"));
	auto* copy = menu.addAction(DatabaseQueryWidget::tr("Копировать"));
	copy->setObjectName(QStringLiteral("DatabaseQueryCopyAction"));
	menu.addSeparator();
	auto* open = menu.addAction(DatabaseQueryWidget::tr("Открыть в редакторе"));
	open->setObjectName(QStringLiteral("DatabaseQueryOpenInEditorAction"));

	const bool enabled = hasDataSelection();
	copyNames->setEnabled(enabled && table->columnCount() > 0);
	copy->setEnabled(enabled);
	open->setEnabled(enabled);

	QObject::connect(copyNames, &QAction::triggered, q, [this] {
		copyColumnNames();
	});
	QObject::connect(copy, &QAction::triggered, q,
		&DatabaseQueryWidget::copySelection);
	QObject::connect(open, &QAction::triggered, q,
		&DatabaseQueryWidget::requestOpenSelectionInEditor);

	menu.exec(globalPos);
}

void DatabaseQueryWidget::Private::showHeaderMenu(QHeaderView* header,
	Qt::Orientation orientation, const QPoint& position) {
	if (!header) {
		return;
	}

	const int logical = header->logicalIndexAt(position);
	if (logical >= 0 && table->rowCount() > 0) {
		auto* model = table->selectionModel();
		const bool selected = model && (orientation == Qt::Horizontal
			? model->isColumnSelected(logical)
			: model->isRowSelected(logical));
		// Правый щелчок по уже выделенному столбцу/строке не трогает
		// выделение: меню работает с ним. По невыделенному — выбирает его.
		if (!selected) {
			if (orientation == Qt::Horizontal) {
				selectColumnFromHeader(logical, Qt::NoModifier, {}, false);
			}
			else {
				selectRowFromHeader(logical, Qt::NoModifier, {}, false);
			}
		}
	}

	showSelectionMenu(header->mapToGlobal(position));
}

DatabaseQueryWidget::DatabaseQueryWidget(DatabasesService* databases, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	d->databases = databases;
	d->buildUi();
	setFocusProxy(d->editor);
}

DatabaseQueryWidget::~DatabaseQueryWidget() = default;

bool DatabaseQueryWidget::eventFilter(QObject* watched, QEvent* event) {
	if (!d->table || event->type() != QEvent::MouseButtonPress) {
		return QWidget::eventFilter(watched, event);
	}

	auto* header = d->table->horizontalHeader();
	auto* rowHeader = d->table->verticalHeader();
	const bool horizontal = watched == header
		|| (header && watched == header->viewport());
	const bool vertical = watched == rowHeader
		|| (rowHeader && watched == rowHeader->viewport());
	if (!horizontal && !vertical) {
		return QWidget::eventFilter(watched, event);
	}

	auto* mouse = static_cast<QMouseEvent*>(event);
	QHeaderView* target = horizontal ? header : rowHeader;
	d->headerPressOrientation = horizontal ? Qt::Horizontal : Qt::Vertical;
	d->headerPressLogical = target
		? target->logicalIndexAt(mouse->position().toPoint()) : -1;

	if (mouse->button() == Qt::LeftButton) {
		d->headerClickFromLeftButton = true;
		d->headerClickModifiers = mouse->modifiers();
		if (auto* model = d->table->selectionModel()) {
			d->headerPressSelection = model->selection();
			d->headerPressTargetSelected = horizontal
				? model->isColumnSelected(d->headerPressLogical)
				: model->isRowSelected(d->headerPressLogical);
		}
		else {
			d->headerPressSelection.clear();
			d->headerPressTargetSelected = false;
		}
	}
	else {
		// Правый щелчок (и другие кнопки) не должны порождать выделение:
		// контекстное меню работает с уже существующим.
		d->headerClickFromLeftButton = false;
		d->headerClickModifiers = Qt::NoModifier;
		d->headerPressSelection.clear();
		d->headerPressTargetSelected = false;
	}

	// Нажатие важно пропустить дальше: заголовок сам обрабатывает изменение
	// ширины и перемещение столбца мышью.
	return QWidget::eventFilter(watched, event);
}

PagedTextEditor* DatabaseQueryWidget::editor() const {
	return d->editor;
}

QSplitter* DatabaseQueryWidget::splitter() const {
	return d->splitter;
}

QTableWidget* DatabaseQueryWidget::resultTable() const {
	return d->table;
}

QLabel* DatabaseQueryWidget::statusLabel() const {
	return d->statusLabel;
}

QString DatabaseQueryWidget::selectedDatabaseKey() const {
	return d->selectedKey;
}

void DatabaseQueryWidget::setSelectedDatabaseKey(const QString& key) {
	if (d->selectedKey == key) {
		return;
	}
	d->selectedKey = key;
	emit selectedDatabaseChanged(key);
}

const QList<SQLiteColumn>& DatabaseQueryWidget::resultSchema() const {
	return d->columns;
}

QString DatabaseQueryWidget::lastError() const {
	return d->lastError;
}

int DatabaseQueryWidget::lastRowCount() const {
	return d->lastRows;
}

QString DatabaseQueryWidget::selectionAsText(const QString& columnDelimiter,
	const QString& rowDelimiter) const {
	auto* model = d->table->selectionModel();
	const int rows = d->table->rowCount();
	const int columns = d->table->columnCount();
	if (!model || !model->hasSelection() || rows <= 0 || columns <= 0) {
		return {};
	}

	QList<int> fullColumns;
	for (int column = 0; column < columns; column++) {
		if (model->isColumnSelected(column)) {
			fullColumns.append(column);
		}
	}
	QList<int> fullRows;
	for (int row = 0; row < rows; row++) {
		if (model->isRowSelected(row)) {
			fullRows.append(row);
		}
	}

	QStringList lines;
	if (!fullColumns.isEmpty() || !fullRows.isEmpty()) {
		QList<int> outputColumns;
		if (!fullRows.isEmpty()) {
			for (int column = 0; column < columns; column++) {
				outputColumns.append(column);
			}
		}
		else {
			outputColumns = fullColumns;
		}
		auto* header = d->table->horizontalHeader();
		std::sort(outputColumns.begin(), outputColumns.end(),
			[header](int left, int right) {
				return header->visualIndex(left) < header->visualIndex(right);
			});

		QList<int> outputRows;
		if (!fullColumns.isEmpty()) {
			for (int row = 0; row < rows; row++) {
				outputRows.append(row);
			}
		}
		else {
			outputRows = fullRows;
		}

		lines.reserve(outputRows.size());
		for (const int row : outputRows) {
			QStringList values;
			values.reserve(outputColumns.size());
			for (const int column : outputColumns) {
				const auto* item = d->table->item(row, column);
				values.append(item ? item->text() : QString());
			}
			lines.append(values.join(columnDelimiter));
		}
	}
	else {
		// Выделенные ячейки: для каждой строки — только выбранные в ней
		// столбцы, в визуальном порядке. Так Ctrl-выбор отдельных ячеек не
		// добавляет пустые ячейки между ними.
		QMap<int, QList<int>> cellsByRow;
		for (const QModelIndex& index : model->selectedIndexes()) {
			cellsByRow[index.row()].append(index.column());
		}
		auto* header = d->table->horizontalHeader();
		for (auto it = cellsByRow.cbegin(); it != cellsByRow.cend(); ++it) {
			QList<int> selectedColumns = it.value();
			std::sort(selectedColumns.begin(), selectedColumns.end(),
				[header](int left, int right) {
					return header->visualIndex(left) < header->visualIndex(right);
				});

			QStringList values;
			values.reserve(selectedColumns.size());
			for (const int column : selectedColumns) {
				const auto* item = d->table->item(it.key(), column);
				values.append(item ? item->text() : QString());
			}
			lines.append(values.join(columnDelimiter));
		}
	}

	return lines.join(rowDelimiter);
}

QString DatabaseQueryWidget::selectedColumnNames(const QString& delimiter) const {
	auto* model = d->table->selectionModel();
	if (!model || !model->hasSelection()) {
		return {};
	}

	QList<int> columns;
	bool allColumns = false;
	for (int row = 0; row < d->table->rowCount() && !allColumns; row++) {
		allColumns = model->isRowSelected(row);
	}
	if (allColumns) {
		for (int column = 0; column < d->table->columnCount(); column++) {
			columns.append(column);
		}
	}
	else {
		columns = d->selectedColumnsInVisualOrder();
	}

	if (allColumns) {
		auto* header = d->table->horizontalHeader();
		std::sort(columns.begin(), columns.end(), [header](int left, int right) {
			return header->visualIndex(left) < header->visualIndex(right);
		});
	}

	QStringList names;
	names.reserve(columns.size());
	for (const int column : columns) {
		names.append(d->headerText(column));
	}
	return names.join(delimiter);
}

void DatabaseQueryWidget::copySelection() {
	DatabaseQueryCopyDialog dialog(this);
	if (dialog.exec() != QDialog::Accepted) {
		return;
	}

	copySelectionWithDelimiters(dialog.columnDelimiter(),
		dialog.rowDelimiter());
}

void DatabaseQueryWidget::copySelectionWithDelimiters(
	const QString& columnDelimiter, const QString& rowDelimiter) {
	QGuiApplication::clipboard()->setText(
		selectionAsText(columnDelimiter, rowDelimiter));
}

void DatabaseQueryWidget::requestOpenSelectionInEditor() {
	emit openInEditorRequested(selectionAsText(QStringLiteral("\t"),
		QStringLiteral("\n")));
}

QString DatabaseQueryWidget::typeGlyph(SQLiteColumnType type) {
	switch (type) {
	case SQLiteColumnType::Integer:
		return QStringLiteral("🔢");
	case SQLiteColumnType::Real:
		return QStringLiteral("½");
	case SQLiteColumnType::Text:
		return QStringLiteral("🔤");
	case SQLiteColumnType::Blob:
		return QStringLiteral("▦");
	case SQLiteColumnType::Null:
	case SQLiteColumnType::Unknown:
	default:
		return QStringLiteral("∅");
	}
}

bool DatabaseQueryWidget::execute() {
	if (!d->databases) {
		return d->fail(tr("Сервис баз данных недоступен"));
	}

	SQLiteConnection* connection = d->databases->openedConnection(d->selectedKey);
	if (!connection) {
		return d->fail(d->selectedKey.isEmpty()
			? tr("Выберите открытую базу данных в списке")
			: tr("Выбранная база данных больше не открыта"));
	}

	// Выделенный запрос важнее всего текста; без выделения выполняется весь SQL.
	const QString selectedSql = d->editor->selectedText().trimmed();
	const QString sql = selectedSql.isEmpty() ? d->editor->text().trimmed() : selectedSql;
	if (sql.isEmpty()) {
		return d->fail(tr("Введите SQL-запрос"));
	}

	const auto reader = connection->executeQuery(sql);
	if (!reader) {
		const QString error = connection->lastError();
		return d->fail(error.isEmpty() ? tr("Не удалось выполнить запрос") : error);
	}

	QList<QVector<QVariant>> rows;
	while (reader->next()) {
		QVector<QVariant> row(reader->columnCount());
		for (int column = 0; column < row.size(); column++) {
			row[column] = reader->value(column);
		}
		rows.append(row);
	}
	if (reader->hasError()) {
		const QString error = reader->error();
		return d->fail(error.isEmpty()
			? tr("Не удалось выполнить запрос") : error);
	}

	// Схема — не константа UI: её отдаёт SQLiteReader снимком
	// SQLiteSchemaReader уже после чтения строк (типы уточнены по значениям).
	const std::unique_ptr<SQLiteSchemaReader> schema = reader->schema();
	if (!schema) {
		return d->fail(tr("Не удалось получить схему результата"));
	}

	const QList<SQLiteColumn> previousColumns = d->columns;
	const bool sameSchema = !previousColumns.isEmpty()
		&& previousColumns == schema->columns();

	HeaderState headerState;
	if (sameSchema && d->table->columnCount() == schema->columnCount()) {
		captureHeaderState(d->table->horizontalHeader(), schema->columnCount(),
			headerState);
	}

	d->fillTable(*schema, rows);
	if (sameSchema && !headerState.widths.isEmpty()) {
		d->restoreHeaderLayout(headerState);
	}
	else {
		d->resetHeaderLayout();
	}

	d->lastRows = rows.size();
	d->lastError.clear();
	const QString message = schema->columnCount() > 0
		? tr("Строк: %1").arg(rows.size())
		: tr("Запрос выполнен");
	d->setStatus(message, false);
	emit executed(true, rows.size(), message);
	return true;
}

void DatabaseQueryWidget::clearResult() {
	d->table->setRowCount(0);
	d->table->setColumnCount(0);
	d->columns.clear();
	d->lastRows = 0;
	d->lastError.clear();
	d->setStatus(tr("Готово"), false);
}
