#include "Content/CollabModule/widgets/collab_guest_room_widget.h"
#include "Content/CollabModule/services/collab_host_service.h"

#include <QDateTime>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

class CollabGuestRoomWidget::Private {
public:
	CollabHostService* host = nullptr;
	QTableWidget* table = nullptr;
	QLabel* empty = nullptr;
};

CollabGuestRoomWidget::CollabGuestRoomWidget(CollabHostService* host,
	QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->host = host;
	auto* layout = new QVBoxLayout(this);
	auto* hint = new QLabel(QStringLiteral(
		"Подключения к серверу, ожидающие решения. Принятый участник "
		"попадает в лобби сервера."), this);
	hint->setWordWrap(true);
	layout->addWidget(hint);
	d->empty = new QLabel(QStringLiteral(
		"Нет подключений, ожидающих решения."), this);
	d->empty->setAlignment(Qt::AlignCenter);
	d->table = new QTableWidget(this);
	d->table->setColumnCount(3);
	d->table->setHorizontalHeaderLabels({ QStringLiteral("Подключение"),
		QStringLiteral("Принять"), QStringLiteral("Отклонить") });
	d->table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
	d->table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
	d->table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
	d->table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	d->table->setSelectionBehavior(QAbstractItemView::SelectRows);
	d->table->verticalHeader()->setVisible(false);
	layout->addWidget(d->empty);
	layout->addWidget(d->table, 1);
	if (host) {
		connect(host, &CollabHostService::serverGuestsChanged, this,
			&CollabGuestRoomWidget::refresh);
		connect(host, &CollabHostService::lobbyAccessGranted, this,
			[this](const PeerId&) { refresh(); });
	}
	refresh();
}

CollabGuestRoomWidget::~CollabGuestRoomWidget() = default;

void CollabGuestRoomWidget::refresh() {
	if (!d->host) {
		return;
	}
	const auto guests = d->host->serverGuests();
	d->table->setRowCount(guests.size());
	for (int row = 0; row < guests.size(); row++) {
		const auto& guest = guests.at(row);
		auto* info = new QTableWidgetItem(QStringLiteral("%1\n%2 · %3")
			.arg(guest.displayName, guest.subject,
				QDateTime::fromMSecsSinceEpoch(guest.requestedAtMs)
					.toString(QStringLiteral("HH:mm:ss"))));
		info->setData(Qt::UserRole, guest.peer.toHex());
		d->table->setItem(row, 0, info);
		auto* accept = new QPushButton(QStringLiteral("✓"), d->table);
		accept->setToolTip(QStringLiteral("Принять в лобби"));
		auto* deny = new QPushButton(QStringLiteral("✕"), d->table);
		deny->setToolTip(QStringLiteral("Отклонить подключение"));
		d->table->setCellWidget(row, 1, accept);
		d->table->setCellWidget(row, 2, deny);
		const QByteArray peer = guest.peer.toHex();
		connect(accept, &QPushButton::clicked, this,
			[this, peer] { approve(peer); });
		connect(deny, &QPushButton::clicked, this,
			[this, peer] { denyPeer(peer); });
	}
	d->empty->setVisible(guests.isEmpty());
	d->table->setVisible(!guests.isEmpty());
}

void CollabGuestRoomWidget::approve(const QByteArray& peerHex) {
	QString error;
	if (!d->host->approveServerGuest(QByteArray::fromHex(peerHex), &error)) {
		emit statusMessage(QStringLiteral("Гость не принят: %1").arg(error), true);
		return;
	}
	emit statusMessage(QStringLiteral("Гость принят в лобби."), false);
	refresh();
}

void CollabGuestRoomWidget::denyPeer(const QByteArray& peerHex) {
	QString error;
	if (!d->host->denyServerGuest(QByteArray::fromHex(peerHex),
		QStringLiteral("Отклонено владельцем."), &error)) {
		emit statusMessage(QStringLiteral("Гость не отклонён: %1").arg(error), true);
		return;
	}
	emit statusMessage(QStringLiteral("Гость отклонён."), false);
	refresh();
}
