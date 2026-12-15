#include "Content/CollabModule/widgets/collab_services_widget.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/widgets/service_create_dialog.h"

#include <QHBoxLayout>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

class CollabServicesWidget::Private {
public:
	CollabHostService* host = nullptr;
	QListWidget* list = nullptr;
};

CollabServicesWidget::CollabServicesWidget(CollabHostService* host, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->host = host;

	d->list = new QListWidget(this);
	auto* buttons = new QHBoxLayout();
	auto* createButton = new QPushButton(QStringLiteral("Создать…"), this);
	auto* enableButton = new QPushButton(QStringLiteral("Включить"), this);
	auto* disableButton = new QPushButton(QStringLiteral("Выключить"), this);
	auto* removeButton = new QPushButton(QStringLiteral("Удалить"), this);
	auto* openButton = new QPushButton(QStringLiteral("Открыть"), this);
	buttons->addWidget(createButton);
	buttons->addWidget(enableButton);
	buttons->addWidget(disableButton);
	buttons->addWidget(removeButton);
	buttons->addWidget(openButton);
	buttons->addStretch(1);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(d->list);
	layout->addLayout(buttons);

	connect(createButton, &QPushButton::clicked, this, &CollabServicesWidget::createService);
	connect(enableButton, &QPushButton::clicked, this,
		[this] { setSelectedEnabled(true); });
	connect(disableButton, &QPushButton::clicked, this,
		[this] { setSelectedEnabled(false); });
	connect(removeButton, &QPushButton::clicked, this, &CollabServicesWidget::removeSelected);
	connect(openButton, &QPushButton::clicked, this, &CollabServicesWidget::openSelected);
	connect(d->list, &QListWidget::itemDoubleClicked, this, &CollabServicesWidget::openSelected);

	if (host) {
		connect(host, &CollabHostService::servicesChanged, this,
			&CollabServicesWidget::refresh);
	}
	refresh();
}

CollabServicesWidget::~CollabServicesWidget() = default;

CollabHostService* CollabServicesWidget::host() const {
	return d->host;
}

QString CollabServicesWidget::selectedId() const {
	const auto* item = d->list->currentItem();
	return item ? item->data(Qt::UserRole).toString() : QString();
}

void CollabServicesWidget::refresh() {
	const QString previous = selectedId();
	d->list->clear();
	if (!d->host) {
		return;
	}
	for (const auto& descriptor : d->host->services()) {
		auto* item = new QListWidgetItem(QStringLiteral("%1  —  %2  —  документов: %3")
			.arg(descriptor.name,
				descriptor.enabled ? QStringLiteral("включён") : QStringLiteral("выключен"))
			.arg(descriptor.documents.size()), d->list);
		item->setData(Qt::UserRole, descriptor.id);
		if (descriptor.id == previous) {
			d->list->setCurrentItem(item);
		}
	}
}

void CollabServicesWidget::createService() {
	if (!d->host) {
		return;
	}
	ServiceCreateDialog dialog(this);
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
	if (!d->host) {
		return;
	}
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
	if (!d->host) {
		return;
	}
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
