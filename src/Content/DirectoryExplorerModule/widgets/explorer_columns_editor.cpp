#include "Content/DirectoryExplorerModule/widgets/explorer_columns_editor.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

class ExplorerColumnsEditor::Private {
public:
	QListWidget* list = nullptr;
	QToolButton* up = nullptr;
	QToolButton* down = nullptr;
	QList<DrillDownColumn> columns;
};

ExplorerColumnsEditor::ExplorerColumnsEditor(
	const QList<DrillDownColumn>& columns, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	setObjectName(QStringLiteral("ExplorerColumnsEditor"));
	d->columns = columns;

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(2);

	d->list = new QListWidget(this);
	d->list->setObjectName(QStringLiteral("ExplorerColumnsList"));
	d->list->setSelectionMode(QAbstractItemView::SingleSelection);
	d->list->setUniformItemSizes(true);
	d->list->setMinimumHeight(120);
	layout->addWidget(d->list, 1);

	auto* buttons = new QHBoxLayout;
	buttons->setContentsMargins(0, 0, 0, 0);
	buttons->setSpacing(2);
	d->up = new QToolButton(this);
	d->up->setObjectName(QStringLiteral("ExplorerColumnsUp"));
	d->up->setText(QStringLiteral("↑"));
	d->up->setToolTip(tr("Переместить колонку выше"));
	d->up->setAutoRaise(true);
	d->up->setFocusPolicy(Qt::NoFocus);
	d->down = new QToolButton(this);
	d->down->setObjectName(QStringLiteral("ExplorerColumnsDown"));
	d->down->setText(QStringLiteral("↓"));
	d->down->setToolTip(tr("Переместить колонку ниже"));
	d->down->setAutoRaise(true);
	d->down->setFocusPolicy(Qt::NoFocus);
	buttons->addWidget(d->up);
	buttons->addWidget(d->down);
	buttons->addStretch(1);
	layout->addLayout(buttons);

	connect(d->up, &QToolButton::clicked, this, [this] { moveSelected(-1); });
	connect(d->down, &QToolButton::clicked, this, [this] { moveSelected(1); });
	connect(d->list, &QListWidget::itemChanged, this, [this] {
		syncVisibility();
	});
	connect(d->list, &QListWidget::currentRowChanged, this,
		[this](int row) {
			d->up->setEnabled(row > 0);
			d->down->setEnabled(row >= 0 && row < d->columns.size() - 1);
		});

	rebuild();
}

ExplorerColumnsEditor::~ExplorerColumnsEditor() = default;

QList<DrillDownColumn> ExplorerColumnsEditor::columns() const {
	return d->columns;
}

void ExplorerColumnsEditor::setColumns(const QList<DrillDownColumn>& columns) {
	d->columns = columns;
	rebuild();
}

void ExplorerColumnsEditor::rebuild() {
	const QSignalBlocker blocker(d->list);
	d->list->clear();

	for (int index = 0; index < d->columns.size(); index++) {
		const auto& column = d->columns.at(index);
		QString text = QStringLiteral("%1  [%2]").arg(column.title, column.alias);
		if (column.mandatory) {
			text += tr(" — обязательно");
		}

		auto* item = new QListWidgetItem(text, d->list);
		item->setData(Qt::UserRole, column.alias);
		item->setToolTip(tr("Колонка «%1», alias: %2").arg(column.title, column.alias));
		item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable & ~Qt::ItemIsEditable);
		if (!column.mandatory) {
			item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
			item->setCheckState(column.visible ? Qt::Checked : Qt::Unchecked);
		}
	}

	if (!d->columns.isEmpty()) {
		const int row = qBound(0, d->list->currentRow(), d->columns.size() - 1);
		d->list->setCurrentRow(row);
	}
	d->up->setEnabled(d->list->currentRow() > 0);
	d->down->setEnabled(d->list->currentRow() < d->columns.size() - 1);
}

void ExplorerColumnsEditor::syncVisibility() {
	bool changed = false;
	for (int index = 0; index < d->columns.size() && index < d->list->count(); index++) {
		auto& column = d->columns[index];
		auto* item = d->list->item(index);
		if (column.mandatory) {
			continue;
		}

		const bool visible = item->checkState() == Qt::Checked;
		if (column.visible != visible) {
			column.visible = visible;
			changed = true;
		}
	}

	if (changed) {
		emit columnsChanged(d->columns);
	}
}

void ExplorerColumnsEditor::moveSelected(int delta) {
	const int row = d->list->currentRow();
	const int target = row + delta;
	if (row < 0 || target < 0 || target >= d->columns.size()) {
		return;
	}

	std::swap(d->columns[row], d->columns[target]);
	rebuild();
	d->list->setCurrentRow(target);
	emit columnsChanged(d->columns);
}
