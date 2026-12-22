#include "Content/CollabModule/widgets/collab_services_widget.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/services/collab_network_service.h"
#include "Content/CollabModule/widgets/service_create_dialog.h"
#include "Libs/DocumentsUI/themes/document_tab_theme.h"
#include "Libs/Engine/scripting/command_context.h"

#include <QColor>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QSignalBlocker>

class CollabServicesWidget::Private {
public:
	CollabHostService* host = nullptr;
	QTableWidget* table = nullptr;
	QLineEdit* serverNameEdit = nullptr;
	DocumentTabTheme theme;
};

CollabServicesWidget::CollabServicesWidget(CollabHostService* host, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->host = host;
	if (host && host->network()) {
		const auto context = host->network()->globalContext();
		if (context) {
			const QString themePath = context->variable(
				QStringLiteral("path.theme")).toString();
			if (!themePath.isEmpty()) {
				d->theme = DocumentTabTheme::loadFromThemeDirectory(themePath);
			}
		}
	}

	d->table = new QTableWidget(this);
	d->serverNameEdit = new QLineEdit(this);
	d->serverNameEdit->setObjectName(QStringLiteral("CollabServerName"));
	d->serverNameEdit->setPlaceholderText(QStringLiteral("Имя сервера"));
	auto* serverRow = new QHBoxLayout();
	auto* serverLabel = new QLabel(QStringLiteral("Сервер:"), this);
	serverRow->addWidget(serverLabel);
	serverRow->addWidget(d->serverNameEdit, 1);
	d->table->setColumnCount(4);
	d->table->setHorizontalHeaderLabels({ QStringLiteral("●"),
		QStringLiteral("Сервис"), QStringLiteral("Документ"),
		QStringLiteral("Действия") });
	d->table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
	d->table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
	d->table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
	d->table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
	d->table->verticalHeader()->setVisible(false);
	d->table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	d->table->setSelectionBehavior(QAbstractItemView::SelectRows);
	d->table->setSelectionMode(QAbstractItemView::SingleSelection);

	auto* buttons = new QHBoxLayout();
	auto addButton = [buttons, this](const QString& glyph, const QString& tooltip,
		auto handler) {
		auto* button = new QPushButton(glyph, this);
		button->setToolTip(tooltip);
		button->setAccessibleName(tooltip);
		button->setFixedWidth(32);
		buttons->addWidget(button);
		connect(button, &QPushButton::clicked, this, handler);
	};
	addButton(QStringLiteral("＋"), QStringLiteral("Создать сервис"),
		[this] { createService(); });
	buttons->addSpacing(8);
	addButton(QStringLiteral("👥"), QStringLiteral("Гостевая комната"),
		[this] { emit openGuestRoomRequested(); });
	addButton(QStringLiteral("🏠"), QStringLiteral("Открыть лобби"),
		[this] { emit openLobbyRequested(); });
	buttons->addStretch(1);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addLayout(serverRow);
	layout->addWidget(d->table);
	layout->addLayout(buttons);

	connect(d->table, &QTableWidget::cellDoubleClicked, this,
		[this](int, int) { openSelected(); });
	if (host) {
		connect(host, &CollabHostService::servicesChanged, this,
			&CollabServicesWidget::refresh);
	}
	connect(d->serverNameEdit, &QLineEdit::editingFinished, this, [this] {
		if (d->host) {
			d->host->setServerName(d->serverNameEdit->text());
		}
	});
	refresh();
}

CollabServicesWidget::~CollabServicesWidget() = default;

CollabHostService* CollabServicesWidget::host() const {
	return d->host;
}

QString CollabServicesWidget::selectedId() const {
	const int row = d->table->currentRow();
	if (row < 0) {
		return {};
	}
	const auto* item = d->table->item(row, 1);
	return item ? item->data(Qt::UserRole).toString() : QString();
}

void CollabServicesWidget::refresh() {
	if (!d->host) {
		return;
	}
	const QString previous = selectedId();
	if (d->host) {
		const QString serverName = d->host->serverName();
		if (d->serverNameEdit->text() != serverName) {
			QSignalBlocker blocker(d->serverNameEdit);
			d->serverNameEdit->setText(serverName);
		}
	}
	d->table->setRowCount(0);
	int row = 0;
	for (const auto& descriptor : d->host->services()) {
		d->table->insertRow(row);
		auto* status = new QTableWidgetItem(
			descriptor.enabled ? QStringLiteral("●") : QStringLiteral("○"));
		status->setTextAlignment(Qt::AlignCenter);
		status->setForeground(descriptor.enabled
			? palette().color(QPalette::Highlight)
			: palette().color(QPalette::Disabled, QPalette::WindowText));
		status->setToolTip(descriptor.enabled
			? QStringLiteral("Сервис включён") : QStringLiteral("Сервис выключен"));
		d->table->setItem(row, 0, status);

		QString glyph = QStringLiteral("📄");
		QColor color;
		if (!descriptor.document.id.isEmpty()) {
			const auto& document = descriptor.document;
			glyph = d->theme.glyphFor(document.documentClass,
				document.documentClass);
			color = d->theme.colorFor(document.documentClass,
				document.documentClass);
			if (glyph.isEmpty()) {
				glyph = QStringLiteral("📄");
			}
		}
		auto* name = new QTableWidgetItem(QStringLiteral("%1  %2")
			.arg(glyph, descriptor.name));
		name->setData(Qt::UserRole, descriptor.id);
		if (color.isValid()) {
			name->setForeground(color);
		}
		name->setToolTip(descriptor.id);
		d->table->setItem(row, 1, name);
		d->table->setItem(row, 2, new QTableWidgetItem(
			descriptor.document.title.isEmpty()
				? descriptor.document.documentClass : descriptor.document.title));
		auto* actions = new QWidget(d->table);
		auto* actionsLayout = new QHBoxLayout(actions);
		actionsLayout->setContentsMargins(0, 0, 0, 0);
		auto* toggle = new QPushButton(descriptor.enabled
			? QStringLiteral("⏸") : QStringLiteral("▶"), actions);
		toggle->setToolTip(descriptor.enabled
			? QStringLiteral("Выключить сервис") : QStringLiteral("Включить сервис"));
		toggle->setFixedWidth(30);
		auto* remove = new QPushButton(QStringLiteral("🗑"), actions);
		remove->setToolTip(QStringLiteral("Удалить сервис"));
		remove->setFixedWidth(30);
		actionsLayout->addWidget(toggle);
		actionsLayout->addWidget(remove);
		d->table->setCellWidget(row, 3, actions);
		const QString serviceId = descriptor.id;
		connect(toggle, &QPushButton::clicked, this,
			[this, serviceId, enabled = descriptor.enabled] {
				QString error;
				if (!d->host->setEnabled(serviceId, !enabled, &error)) {
					emit statusMessage(QStringLiteral("Сервис не изменён: %1")
						.arg(error), true);
				}
			});
		connect(remove, &QPushButton::clicked, this, [this, serviceId] {
			if (QMessageBox::question(this, QStringLiteral("Удалить сервис"),
				QStringLiteral("Удалить сервис %1? Документ останется локальным.")
					.arg(serviceId)) != QMessageBox::Yes) {
				return;
			}
			QString error;
			if (!d->host->removeService(serviceId, &error)) {
				emit statusMessage(QStringLiteral("Сервис не удалён: %1").arg(error),
					true);
			}
		});
		if (descriptor.id == previous) {
			d->table->selectRow(row);
		}
		row++;
	}
}

void CollabServicesWidget::createService() {
	if (!d->host) {
		return;
	}
	const auto context = d->host && d->host->network()
		? d->host->network()->globalContext() : nullptr;
	ServiceCreateDialog dialog(context, this);
	if (dialog.exec() != QDialog::Accepted) {
		return;
	}
	QString id;
	QString error;
	if (!d->host->shareDocument(dialog.documentClass(), dialog.documentId(),
		dialog.title(), dialog.serviceName(), dialog.storageKind(),
		dialog.storageRef(), &id, &error)) {
		emit statusMessage(QStringLiteral("Сервис не создан: %1").arg(error), true);
		return;
	}
	emit statusMessage(QStringLiteral("Сервис создан: %1").arg(id), false);
	refresh();
}

void CollabServicesWidget::setSelectedEnabled(bool enabled) {
	const QString id = selectedId();
	if (id.isEmpty()) {
		emit statusMessage(QStringLiteral("Выберите сервис."), true);
		return;
	}
	QString error;
	if (!d->host->setEnabled(id, enabled, &error)) {
		emit statusMessage(QStringLiteral("Сервис не изменён: %1").arg(error), true);
		return;
	}
	emit statusMessage(enabled ? QStringLiteral("Сервис включён.")
		: QStringLiteral("Сервис выключен."), false);
}

void CollabServicesWidget::removeSelected() {
	const QString id = selectedId();
	if (id.isEmpty()) {
		emit statusMessage(QStringLiteral("Выберите сервис."), true);
		return;
	}
	const auto answer = QMessageBox::question(this, QStringLiteral("Удалить сервис"),
		QStringLiteral("Удалить сервис %1? Документ останется локальным.").arg(id));
	if (answer != QMessageBox::Yes) {
		return;
	}
	QString error;
	if (!d->host->removeService(id, &error)) {
		emit statusMessage(QStringLiteral("Сервис не удалён: %1").arg(error), true);
		return;
	}
	emit statusMessage(QStringLiteral("Сервис удалён."), false);
}

void CollabServicesWidget::openSelected() {
	const QString id = selectedId();
	if (!id.isEmpty()) {
		emit openServiceRequested(id);
	}
}
