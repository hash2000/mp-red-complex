#include "Content/CollabModule/widgets/collab_network_widget.h"
#include "Content/CollabModule/services/collab_network_service.h"

#include <QCheckBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

class CollabNetworkWidget::Private {
public:
	CollabNetworkWidget* q = nullptr;
	CollabNetworkService* service = nullptr;
	QCheckBox* enabledCheck = nullptr;
	QLabel* statusValue = nullptr;
	QLabel* peerIdValue = nullptr;
	QLabel* portValue = nullptr;
	QListWidget* peersList = nullptr;
	QTimer* refreshTimer = nullptr;
	bool updating = false;
};

CollabNetworkWidget::CollabNetworkWidget(CollabNetworkService* service,
	QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	d->service = service;

	auto* tabs = new QTabWidget(this);

	auto* networkTab = new QWidget(tabs);
	auto* networkLayout = new QVBoxLayout(networkTab);
	d->enabledCheck = new QCheckBox(QStringLiteral("Сетевой режим"), networkTab);
	auto* networkHeader = new QHBoxLayout();
	networkHeader->addWidget(d->enabledCheck);
	networkHeader->addStretch(1);
	auto* servicesButton = new QPushButton(QStringLiteral("🧩"), networkTab);
	servicesButton->setToolTip(QStringLiteral("Перейти к сервисам"));
	servicesButton->setAccessibleName(QStringLiteral("Сервисы"));
	networkHeader->addWidget(servicesButton);
	auto* lobbyButton = new QPushButton(QStringLiteral("🏠"), networkTab);
	lobbyButton->setToolTip(QStringLiteral("Открыть лобби"));
	lobbyButton->setAccessibleName(QStringLiteral("Лобби"));
	networkHeader->addWidget(lobbyButton);
	networkLayout->addLayout(networkHeader);

	auto* form = new QFormLayout();
	d->statusValue = new QLabel(networkTab);
	d->peerIdValue = new QLabel(networkTab);
	d->portValue = new QLabel(networkTab);
	d->peerIdValue->setTextInteractionFlags(Qt::TextSelectableByMouse);
	form->addRow(QStringLiteral("Состояние"), d->statusValue);
	form->addRow(QStringLiteral("peerId"), d->peerIdValue);
	form->addRow(QStringLiteral("Порт"), d->portValue);
	networkLayout->addLayout(form);
	networkLayout->addStretch(1);
	tabs->addTab(networkTab, QStringLiteral("Сеть"));

	auto* peersTab = new QWidget(tabs);
	auto* peersLayout = new QVBoxLayout(peersTab);
	d->peersList = new QListWidget(peersTab);
	peersLayout->addWidget(d->peersList);
	auto* refreshButton = new QPushButton(QStringLiteral("Обновить"), peersTab);
	peersLayout->addWidget(refreshButton);
	tabs->addTab(peersTab, QStringLiteral("Рядом"));

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(tabs);

	connect(d->enabledCheck, &QCheckBox::toggled, this, [this](bool checked) {
		if (d->updating) {
			return;
		}
		QString error;
		if (!d->service || !d->service->setEnabled(checked, &error)) {
			emit statusMessage(error.isEmpty()
				? QStringLiteral("Не удалось изменить сетевой режим.") : error, true);
			refresh();
			return;
		}
		emit statusMessage(checked ? QStringLiteral("Сетевой режим включён.")
			: QStringLiteral("Сетевой режим выключен."), false);
		refresh();
	});
	connect(refreshButton, &QPushButton::clicked, this,
		&CollabNetworkWidget::refresh);
	connect(servicesButton, &QPushButton::clicked, this,
		&CollabNetworkWidget::openServicesRequested);
	connect(lobbyButton, &QPushButton::clicked, this,
		&CollabNetworkWidget::openLobbyRequested);

	if (d->service) {
		connect(d->service, &CollabNetworkService::statusChanged, this,
			&CollabNetworkWidget::refresh);
		connect(d->service, &CollabNetworkService::peersChanged, this,
			&CollabNetworkWidget::refresh);
		connect(d->service, &CollabNetworkService::errorOccurred, this,
			[this](const QString& message) { emit statusMessage(message, true); });
	}

	d->refreshTimer = new QTimer(this);
	d->refreshTimer->setInterval(1500);
	connect(d->refreshTimer, &QTimer::timeout, this, &CollabNetworkWidget::refresh);
	d->refreshTimer->start();

	refresh();
}

CollabNetworkWidget::~CollabNetworkWidget() = default;

CollabNetworkService* CollabNetworkWidget::service() const {
	return d->service;
}

void CollabNetworkWidget::refresh() {
	if (!d->service) {
		d->enabledCheck->setEnabled(false);
		d->statusValue->setText(QStringLiteral("недоступно"));
		return;
	}

	d->updating = true;
	d->enabledCheck->setChecked(d->service->isNetworkEnabled());
	d->updating = false;

	const bool running = d->service->isRunning();
	d->statusValue->setText(running ? QStringLiteral("Включён")
		: QStringLiteral("Выключен"));
	d->peerIdValue->setText(QString::fromLatin1(d->service->localPeerId()));
	d->portValue->setText(QString::number(d->service->localPort()));

	d->peersList->clear();
	const auto peers = d->service->discoveredPeers();
	for (const auto& peer : peers) {
		const QString name = peer.displayName.isEmpty()
			? QStringLiteral("не проверено") : peer.displayName;
		const QString id = QString::fromLatin1(peer.id);
		auto* item = new QListWidgetItem(QStringLiteral("%1 — %2:%3  %4")
			.arg(name).arg(peer.address.toString()).arg(peer.port)
			.arg(id.left(8)), d->peersList);
		item->setData(Qt::UserRole, id);
	}
	if (peers.isEmpty()) {
		d->peersList->addItem(QStringLiteral("Соседей нет"));
	}
}
