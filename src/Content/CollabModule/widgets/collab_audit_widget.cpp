#include "Content/CollabModule/widgets/collab_audit_widget.h"
#include "Content/CollabModule/services/collab_host_service.h"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QTableWidget>
#include <QVBoxLayout>

class CollabAuditWidget::Private {
public:
	CollabHostService* host = nullptr;
	QString serviceId;
	QTableWidget* table = nullptr;
};

CollabAuditWidget::CollabAuditWidget(CollabHostService* host,
	const QString& serviceId, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->host = host;
	d->serviceId = serviceId;
	auto* layout = new QVBoxLayout(this);
	d->table = new QTableWidget(this);
	d->table->setObjectName(QStringLiteral("CollabAuditTable"));
	d->table->setColumnCount(5);
	d->table->setHorizontalHeaderLabels({ QStringLiteral("Время"),
		QStringLiteral("Кто"), QStringLiteral("Действие"),
		QStringLiteral("Цель"), QStringLiteral("Детали") });
	d->table->horizontalHeader()->setStretchLastSection(true);
	d->table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	d->table->setSelectionBehavior(QAbstractItemView::SelectRows);
	d->table->setContextMenuPolicy(Qt::CustomContextMenu);
	connect(d->table, &QTableWidget::customContextMenuRequested, this,
		[this](const QPoint& position) {
			const auto* item = d->table->itemAt(position);
			if (!item) {
				return;
			}
			const int row = item->row();
			QMenu menu(this);
			auto* copy = menu.addAction(QStringLiteral("Копировать"));
			copy->setToolTip(QStringLiteral("Копировать строку как JSON"));
			if (menu.exec(d->table->viewport()->mapToGlobal(position)) != copy) {
				return;
			}
			QJsonObject object;
			object.insert(QStringLiteral("time"),
				d->table->item(row, 0) ? d->table->item(row, 0)->text() : QString());
			object.insert(QStringLiteral("actor"),
				d->table->item(row, 1) ? d->table->item(row, 1)->text() : QString());
			object.insert(QStringLiteral("action"),
				d->table->item(row, 2) ? d->table->item(row, 2)->text() : QString());
			object.insert(QStringLiteral("target"),
				d->table->item(row, 3) ? d->table->item(row, 3)->text() : QString());
			object.insert(QStringLiteral("details"),
				d->table->item(row, 4) ? d->table->item(row, 4)->text() : QString());
			QApplication::clipboard()->setText(
				QString::fromUtf8(QJsonDocument(object).toJson(
					QJsonDocument::Compact)));
		});
	layout->addWidget(d->table);
	if (d->host) {
		connect(d->host, &CollabHostService::auditAppended, this,
			[this] { refresh(); });
	}
	refresh();
}

CollabAuditWidget::~CollabAuditWidget() = default;

void CollabAuditWidget::refresh() {
	if (!d->host || !d->table) {
		return;
	}
	const auto entries = d->serviceId.isEmpty()
		? d->host->auditServer(500)
		: d->host->audit(d->serviceId, 500);
	d->table->setRowCount(entries.size());
	for (int row = 0; row < entries.size(); row++) {
		const auto& entry = entries.at(row);
		d->table->setItem(row, 0, new QTableWidgetItem(
			QDateTime::fromMSecsSinceEpoch(entry.timestampMs)
				.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))));
		d->table->setItem(row, 1, new QTableWidgetItem(entry.actor));
		d->table->setItem(row, 2, new QTableWidgetItem(entry.action));
		d->table->setItem(row, 3, new QTableWidgetItem(entry.target));
		d->table->setItem(row, 4, new QTableWidgetItem(entry.details));
	}
	d->table->resizeColumnsToContents();
}
