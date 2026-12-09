#include "Content/TextEditorModule/widgets/recent_files_widget.h"

#include <QAbstractItemView>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

RecentFilesWidget::RecentFilesWidget(QWidget* parent)
	: QWidget(parent) {
	setObjectName(QStringLiteral("RecentFilesWidget"));

	table = new QTableWidget(0, 2, this);
	table->setObjectName(QStringLiteral("RecentFilesTable"));
	table->setHorizontalHeaderLabels({ tr("Путь"), tr("Название") });
	table->horizontalHeader()->setStretchLastSection(true);
	table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
	table->verticalHeader()->setVisible(false);
	table->setSelectionBehavior(QAbstractItemView::SelectRows);
	table->setSelectionMode(QAbstractItemView::ExtendedSelection);
	table->setEditTriggers(QAbstractItemView::DoubleClicked
		| QAbstractItemView::EditKeyPressed
		| QAbstractItemView::AnyKeyPressed);
	connect(table, &QTableWidget::itemChanged, this, [this] {
		emit changed();
	});

	auto* openButton = new QPushButton(tr("Открыть"), this);
	openButton->setObjectName(QStringLiteral("RecentFilesOpenButton"));
	connect(openButton, &QPushButton::clicked, this, [this] {
		const int row = table->currentRow();
		const QTableWidgetItem* item = row >= 0 ? table->item(row, 0) : nullptr;
		const QString path = item ? item->text().trimmed() : QString();
		if (!path.isEmpty()) {
			emit openRequested(path);
		}
	});

	auto* addButton = new QPushButton(tr("Добавить"), this);
	addButton->setObjectName(QStringLiteral("RecentFilesAddButton"));
	connect(addButton, &QPushButton::clicked, this, [this] {
		addEmptyRow();
		emit changed();
	});

	auto* removeButton = new QPushButton(tr("Удалить"), this);
	removeButton->setObjectName(QStringLiteral("RecentFilesRemoveButton"));
	connect(removeButton, &QPushButton::clicked, this, [this] {
		const auto rows = table->selectionModel()
			? table->selectionModel()->selectedRows() : QModelIndexList();
		QList<int> indexes;
		for (const QModelIndex& index : rows) {
			indexes.append(index.row());
		}
		std::sort(indexes.begin(), indexes.end(), std::greater<int>());
		const QSignalBlocker blocker(table);
		for (int row : indexes) {
			table->removeRow(row);
		}
		emit changed();
	});

	auto* saveButton = new QPushButton(tr("Сохранить"), this);
	saveButton->setObjectName(QStringLiteral("RecentFilesSaveButton"));
	connect(saveButton, &QPushButton::clicked, this, [this] {
		emit saveRequested();
	});

	auto* reloadButton = new QPushButton(tr("Обновить"), this);
	reloadButton->setObjectName(QStringLiteral("RecentFilesReloadButton"));
	connect(reloadButton, &QPushButton::clicked, this, [this] {
		emit reloadRequested();
	});

	auto* buttons = new QHBoxLayout;
	buttons->addWidget(openButton);
	buttons->addWidget(addButton);
	buttons->addWidget(removeButton);
	buttons->addWidget(saveButton);
	buttons->addWidget(reloadButton);
	buttons->addStretch();

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(table);
	layout->addLayout(buttons);
}

void RecentFilesWidget::setFiles(const QList<TextRecentFile>& files) {
	const QSignalBlocker blocker(table);
	table->setRowCount(0);
	for (const TextRecentFile& file : files) {
		const int row = table->rowCount();
		table->insertRow(row);
		table->setItem(row, 0, new QTableWidgetItem(file.path));
		table->setItem(row, 1, new QTableWidgetItem(file.title));
	}
}

QList<TextRecentFile> RecentFilesWidget::files() const {
	QList<TextRecentFile> result;
	for (int row = 0; row < table->rowCount(); row++) {
		const QTableWidgetItem* pathItem = table->item(row, 0);
		const QTableWidgetItem* titleItem = table->item(row, 1);
		const QString path = pathItem ? pathItem->text().trimmed() : QString();
		if (path.isEmpty()) {
			continue;
		}
		TextRecentFile file;
		file.path = path;
		file.title = titleItem ? titleItem->text().trimmed() : QString();
		result.append(file);
	}
	return result;
}

void RecentFilesWidget::addEmptyRow() {
	const int row = table->rowCount();
	table->insertRow(row);
	table->setItem(row, 0, new QTableWidgetItem(QString()));
	table->setItem(row, 1, new QTableWidgetItem(QString()));
	table->editItem(table->item(row, 0));
}
