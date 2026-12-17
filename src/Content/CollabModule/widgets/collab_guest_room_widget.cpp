#include "Content/CollabModule/widgets/collab_guest_room_widget.h"
#include "Content/CollabModule/services/collab_host_service.h"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

class CollabGuestRoomWidget::Private {
public:
	CollabHostService* host = nullptr;
	QString serviceId;
	QTableWidget* table = nullptr;
	QLabel* empty = nullptr;
};

CollabGuestRoomWidget::CollabGuestRoomWidget(CollabHostService* host,
	const QString& serviceId, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->host = host;
	d->serviceId = serviceId;
	auto* layout = new QVBoxLayout(this);
	d->empty = new QLabel(QStringLiteral(
		"Нет подключений, ожидающих решения."), this);
	d->empty->setAlignment(Qt::AlignCenter);
	d->table = new QTableWidget(this);
	d->table->setColumnCount(3);
	d->table->setHorizontalHeaderLabels({ QStringLiteral("Подключение"),
		QStringLiteral("Принять"), QStringLiteral("Отклонить") });
	d->table->horizontalHeader()->setStretchLastSection(false);
	d->table->horizontalHeader()->setSectionResizeMode(
		0, QHeaderView::Stretch);
	d->table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	d->table->setSelectionBehavior(QAbstractItemView::SelectRows);
	d->table->verticalHeader()->setVisible(false);
	layout->addWidget(d->empty);
	layout->addWidget(d->table, 1);

	auto* inviteButton = new QPushButton(
		QStringLiteral("🔗 Создать приглашение"), this);
	inviteButton->setToolTip(QStringLiteral("Создать пригласительный токен"));
	auto* buttons = new QHBoxLayout();
	buttons->addWidget(inviteButton);
	buttons->addStretch(1);
	layout->addLayout(buttons);

	connect(inviteButton, &QPushButton::clicked, this,
		&CollabGuestRoomWidget::createInvite);
	if (host) {
		connect(host, &CollabHostService::guestChanged, this,
			[this](const QString& service) {
				if (service == d->serviceId) {
					refresh();
				}
			});
		connect(host, &CollabHostService::guestRequested, this,
			[this](const QString&, const PeerId&, const QString&) { refresh(); });
	}
	refresh();
}

CollabGuestRoomWidget::~CollabGuestRoomWidget() = default;

void CollabGuestRoomWidget::refresh() {
	if (!d->host) {
		return;
	}
	const auto guests = d->host->pendingGuests(d->serviceId);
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
		accept->setToolTip(QStringLiteral("Принять участника"));
		auto* deny = new QPushButton(QStringLiteral("✕"), d->table);
		deny->setToolTip(QStringLiteral("Отклонить участника"));
		d->table->setCellWidget(row, 1, accept);
		d->table->setCellWidget(row, 2, deny);
		const QByteArray peer = guest.peer.toHex();
		connect(accept, &QPushButton::clicked, this,
			[this, peer] { approve(peer); });
		connect(deny, &QPushButton::clicked, this,
			[this, peer, row] {
				Q_UNUSED(row);
				denyPeer(peer);
			});
	}
	d->empty->setVisible(guests.isEmpty());
	d->table->setVisible(!guests.isEmpty());
}

void CollabGuestRoomWidget::approve(const QByteArray& peerHex) {
	QString error;
	if (!d->host->approveGuest(d->serviceId, QByteArray::fromHex(peerHex),
		ServiceRole::Member, &error)) {
		emit statusMessage(QStringLiteral("Гость не принят: %1").arg(error), true);
		return;
	}
	emit statusMessage(QStringLiteral("Гость принят."), false);
	refresh();
}

void CollabGuestRoomWidget::denyPeer(const QByteArray& peerHex) {
	QString error;
	if (!d->host->denyGuest(d->serviceId, QByteArray::fromHex(peerHex),
		QStringLiteral("Отклонено владельцем."), &error)) {
		emit statusMessage(QStringLiteral("Гость не отклонён: %1").arg(error), true);
		return;
	}
	emit statusMessage(QStringLiteral("Гость отклонён."), false);
	refresh();
}

void CollabGuestRoomWidget::createInvite() {
	QString token;
	QString error;
	if (!d->host->createInvite(d->serviceId, ServiceRole::Guest, 3600, 1,
		&token, &error)) {
		emit statusMessage(QStringLiteral("Приглашение не создано: %1").arg(error), true);
		return;
	}
	QDialog dialog(this);
	dialog.setWindowTitle(QStringLiteral("Приглашение"));
	auto* layout = new QVBoxLayout(&dialog);
	auto* field = new QPlainTextEdit(token, &dialog);
	field->setReadOnly(true);
	field->setMinimumHeight(110);
	layout->addWidget(field);
	auto* help = new QLabel(QStringLiteral(
		"Скопируйте ссылку и передайте её приглашённому. Ссылка одноразовая "
		"и действует 1 час; после принятия участник появится в списке "
		"подключений гостевой комнаты."), &dialog);
	help->setWordWrap(true);
	layout->addWidget(help);
	auto* actions = new QHBoxLayout();
	auto* copy = new QPushButton(QStringLiteral("⧉"), &dialog);
	copy->setToolTip(QStringLiteral("Копировать в буфер"));
	auto* cancel = new QPushButton(QStringLiteral("Отмена"), &dialog);
	actions->addWidget(copy);
	actions->addStretch(1);
	actions->addWidget(cancel);
	layout->addLayout(actions);
	connect(copy, &QPushButton::clicked, &dialog, [field] {
		QApplication::clipboard()->setText(field->toPlainText());
	});
	connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
	dialog.resize(620, 260);
	dialog.exec();
}
