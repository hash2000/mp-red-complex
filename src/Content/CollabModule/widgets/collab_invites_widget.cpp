#include "Content/CollabModule/widgets/collab_invites_widget.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/services/collab_names_service.h"

#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace {

QString roleTitle(const QString& role) {
	if (role == QStringLiteral("admin")) {
		return QStringLiteral("Администратор");
	}
	if (role == QStringLiteral("moderator")) {
		return QStringLiteral("Модератор");
	}
	if (role == QStringLiteral("member")) {
		return QStringLiteral("Участник");
	}
	return QStringLiteral("Гость");
}

QString formatDate(qint64 ms) {
	return QDateTime::fromMSecsSinceEpoch(ms).toString(QStringLiteral("dd.MM.yyyy HH:mm"));
}

} // namespace

struct CollabInvitesWidget::Private {
	CollabHostService* host = nullptr;
	QComboBox* filterCombo = nullptr;
	QTableWidget* table = nullptr;
	QPushButton* copyButton = nullptr;
	QPushButton* revokeButton = nullptr;
	QPushButton* openServiceButton = nullptr;
	QPushButton* acceptButton = nullptr;
	QTimer* expiryTimer = nullptr;
	QString filterServiceId;
	bool syncingFilter = false;
	bool acceptPending = false;

	void refreshCombo();
};

CollabInvitesWidget::CollabInvitesWidget(CollabHostService* host,
	QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->host = host;
	setObjectName(QStringLiteral("CollabInvitesRoot"));

	auto* rootLayout = new QVBoxLayout(this);
	rootLayout->setContentsMargins(0, 0, 0, 0);

	auto* filterRow = new QHBoxLayout();
	auto* filterLabel = new QLabel(QStringLiteral("Сервис:"), this);
	d->filterCombo = new QComboBox(this);
	d->filterCombo->setObjectName(QStringLiteral("CollabInvitesServiceFilter"));
	filterRow->addWidget(filterLabel);
	filterRow->addWidget(d->filterCombo, 1);

	auto* createButton = new QPushButton(QStringLiteral("Выдать…"), this);
	createButton->setObjectName(QStringLiteral("CollabInvitesCreate"));
	createButton->setToolTip(QStringLiteral("Выдать новое приглашение"));
	filterRow->addWidget(createButton);
	rootLayout->addLayout(filterRow);

	d->table = new QTableWidget(this);
	d->table->setObjectName(QStringLiteral("CollabInvitesTable"));
	d->table->setColumnCount(7);
	d->table->setHorizontalHeaderLabels({
		QStringLiteral("Сервис"), QStringLiteral("Роль"),
		QStringLiteral("Статус"), QStringLiteral("Использовано"),
		QStringLiteral("Выдано"), QStringLiteral("Истекает"),
		QStringLiteral("Приняли") });
	d->table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
	for (int column = 1; column < 7; ++column) {
		d->table->horizontalHeader()->setSectionResizeMode(column,
			QHeaderView::ResizeToContents);
	}
	d->table->verticalHeader()->setVisible(false);
	d->table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	d->table->setSelectionBehavior(QAbstractItemView::SelectRows);
	d->table->setSelectionMode(QAbstractItemView::SingleSelection);
	d->table->setAlternatingRowColors(true);
	rootLayout->addWidget(d->table, 1);

	auto* actions = new QHBoxLayout();
	auto addGlyphButton = [actions, this](const QString& glyph,
		const QString& objectName, const QString& tooltip, auto handler) -> QPushButton* {
		auto* button = new QPushButton(glyph, this);
		button->setObjectName(objectName);
		button->setToolTip(tooltip);
		button->setAccessibleName(tooltip);
		button->setFixedWidth(32);
		actions->addWidget(button);
		connect(button, &QPushButton::clicked, this, handler);
		return button;
	};
	d->copyButton = addGlyphButton(QStringLiteral("⧉"),
		QStringLiteral("CollabInvitesCopyToken"),
		QStringLiteral("Копировать токен выбранного активного приглашения"),
		[this] {
			const int row = d->table->currentRow();
			if (row < 0) {
				return;
			}
			const auto* item = d->table->item(row, 0);
			const QString token = item ? item->data(Qt::UserRole + 2).toString() : QString();
			if (token.isEmpty()) {
				emit statusMessage(QStringLiteral(
					"Токен этого приглашения не сохранён (выдано до таблицы)."), true);
				return;
			}
			QGuiApplication::clipboard()->setText(token);
			emit statusMessage(QStringLiteral("Токен скопирован в буфер обмена."), false);
		});

	d->revokeButton = addGlyphButton(QStringLiteral("✕"),
		QStringLiteral("CollabInvitesRevoke"),
		QStringLiteral("Отозвать выбранное приглашение"),
		[this] {
			const QString jti = selectedJti();
			if (jti.isEmpty()) {
				return;
			}
			if (QMessageBox::question(this, QStringLiteral("Отзыв приглашения"),
				QStringLiteral("Отозвать выбранное приглашение?")) != QMessageBox::Yes) {
				return;
			}
			revokeInviteId(jti);
		});

	d->acceptButton = addGlyphButton(QStringLiteral("🔑"),
		QStringLiteral("CollabInvitesAccept"),
		QStringLiteral("Принять приглашение…"), [this] { acceptInviteDialog(); });

	d->openServiceButton = addGlyphButton(QStringLiteral("🔌"),
		QStringLiteral("CollabInvitesOpenService"),
		QStringLiteral("Открыть сервис выбранного приглашения"),
		[this] {
			const int row = d->table->currentRow();
			const auto* item = row >= 0 ? d->table->item(row, 0) : nullptr;
			const QString serviceId = item
				? item->data(Qt::UserRole).toString() : QString();
			if (!serviceId.isEmpty()) {
				emit openServiceRequested(serviceId);
			}
		});

	addGlyphButton(QStringLiteral("↻"), QStringLiteral("CollabInvitesRefresh"),
		QStringLiteral("Обновить таблицу"), [this] { refresh(); });
	actions->addStretch(1);
	rootLayout->addLayout(actions);

	connect(createButton, &QPushButton::clicked, this,
		[this] { createInviteDialog(); });
	connect(d->filterCombo, &QComboBox::currentIndexChanged, this,
		[this](int index) {
			if (d->syncingFilter || index < 0) {
				return;
			}
			const QString filter = d->filterCombo->itemData(index).toString();
			if (d->filterServiceId == filter) {
				return;
			}
			d->filterServiceId = filter;
			refresh();
			emit serviceFilterChanged(filter);
		});
	connect(d->table, &QTableWidget::itemSelectionChanged, this,
		[this] { updateActionButtons(); });

	if (host) {
		connect(host, &CollabHostService::invitesChanged, this,
			[this](const QString&) { refresh(); });
		connect(host, &CollabHostService::servicesChanged, this,
			[this] {
				const QString current = d->filterServiceId;
				d->refreshCombo();
				setServiceFilter(current);
				refresh();
			});
	}

	d->expiryTimer = new QTimer(this);
	d->expiryTimer->setInterval(30000);
	connect(d->expiryTimer, &QTimer::timeout, this, [this] { refresh(); });
	d->expiryTimer->start();

	d->filterServiceId.clear();
	d->refreshCombo();
	refresh();
	updateActionButtons();
}

CollabInvitesWidget::~CollabInvitesWidget() = default;

void CollabInvitesWidget::Private::refreshCombo() {
	if (!filterCombo) {
		return;
	}
	const QString keep = filterServiceId;
	const bool blocked = syncingFilter;
	syncingFilter = true;
	filterCombo->clear();
	filterCombo->addItem(QStringLiteral("Все мои сервисы"), QString());
	if (host) {
		for (const auto& descriptor : host->services()) {
			filterCombo->addItem(descriptor.name.isEmpty() ? descriptor.id : descriptor.name,
				descriptor.id);
		}
	}
	const int index = filterCombo->findData(keep);
	filterCombo->setCurrentIndex(index >= 0 ? index : 0);
	syncingFilter = blocked;
}

void CollabInvitesWidget::setServiceFilter(const QString& serviceId) {
	d->filterServiceId = serviceId;
	d->syncingFilter = true;
	int index = d->filterCombo->findData(serviceId);
	if (index < 0 && !serviceId.isEmpty()) {
		d->filterCombo->addItem(serviceId, serviceId);
		index = d->filterCombo->findData(serviceId);
	}
	d->filterCombo->setCurrentIndex(index >= 0 ? index : 0);
	d->syncingFilter = false;
	refresh();
}

QString CollabInvitesWidget::serviceFilter() const {
	return d->filterServiceId;
}

QString CollabInvitesWidget::selectedJti() const {
	const int row = d->table->currentRow();
	const auto* item = row >= 0 ? d->table->item(row, 0) : nullptr;
	return item ? item->data(Qt::UserRole + 1).toString() : QString();
}

int CollabInvitesWidget::rowCount() const {
	return d->table->rowCount();
}

void CollabInvitesWidget::refresh() {
	if (!d->host || !d->table) {
		return;
	}
	const QString selectedJtiValue = selectedJti();
	const auto now = QDateTime::currentMSecsSinceEpoch();

	QVector<InviteRecord> records = d->host->invites(d->filterServiceId);
	std::sort(records.begin(), records.end(), [](const InviteRecord& a, const InviteRecord& b) {
		return a.issuedAtMs > b.issuedAtMs;
	});
	QVector<InviteUse> uses;
	uses = d->host->inviteUses(d->filterServiceId);
	QHash<QString, QStringList> subjectsByJti;
	QHash<QString, QStringList> detailsByJti;
	auto* names = d->host->names();
	for (const auto& use : uses) {
		QString display = use.subject;
		if (names) {
			display = names->displayName(use.subject, use.subject.left(20));
		}
		subjectsByJti[use.jti].append(display);
		detailsByJti[use.jti].append(QStringLiteral("%1 · %2").arg(display,
			QDateTime::fromMSecsSinceEpoch(use.usedAtMs)
				.toString(QStringLiteral("dd.MM HH:mm:ss"))));
	}

	const QSignalBlocker blocker(d->table);
	d->table->setRowCount(0);
	d->table->setRowCount(records.size());
	int restoreRow = -1;
	int activeCount = 0;

	for (int row = 0; row < records.size(); ++row) {
		const auto& record = records.at(row);
		const InviteStatus status = inviteStatus(record, now);
		if (status == InviteStatus::Active) {
			++activeCount;
		}

		QString serviceName = record.serviceId;
		if (const auto service = d->host->service(record.serviceId)) {
			if (!service->name.isEmpty()) {
				serviceName = service->name;
			}
		}

		auto* serviceItem = new QTableWidgetItem(serviceName);
		serviceItem->setData(Qt::UserRole, record.serviceId);
		serviceItem->setData(Qt::UserRole + 1, record.jti);
		serviceItem->setData(Qt::UserRole + 2, record.token);
		serviceItem->setToolTip(record.serviceId);
		d->table->setItem(row, 0, serviceItem);

		auto setCell = [this](int r, int c, const QString& text) {
			auto* cell = new QTableWidgetItem(text);
			d->table->setItem(r, c, cell);
		};
		setCell(row, 1, roleTitle(record.role));
		auto* statusCell = new QTableWidgetItem(inviteStatusTitle(status));
		statusCell->setData(Qt::UserRole, inviteStatusName(status));
		d->table->setItem(row, 2, statusCell);
		setCell(row, 3, QStringLiteral("%1/%2").arg(record.uses).arg(record.maxUses));
		setCell(row, 4, formatDate(record.issuedAtMs));
		setCell(row, 5, formatDate(record.expiresAtMs));
		auto* usedByCell = new QTableWidgetItem(
			subjectsByJti.value(record.jti).join(QStringLiteral(", ")));
		usedByCell->setToolTip(detailsByJti.value(record.jti).join(QStringLiteral("\n")));
		d->table->setItem(row, 6, usedByCell);

		if (record.jti == selectedJtiValue) {
			restoreRow = row;
		}
	}

	if (restoreRow >= 0) {
		d->table->selectRow(restoreRow);
	}
	else if (d->table->rowCount() > 0 && d->table->currentRow() < 0) {
		d->table->selectRow(0);
	}
	emit summaryChanged(records.size(), activeCount);
	updateActionButtons();
}

void CollabInvitesWidget::updateActionButtons() {
	const int row = d->table->currentRow();
	bool hasRow = false;
	bool canCopy = false;
	bool canRevoke = false;
	if (row >= 0 && d->table->item(row, 0) && d->table->item(row, 2)) {
		hasRow = true;
		const QString statusName = d->table->item(row, 2)
			->data(Qt::UserRole).toString();
		const QString token = d->table->item(row, 0)->data(Qt::UserRole + 2).toString();
		canCopy = statusName == QLatin1String("active") && !token.isEmpty();
		canRevoke = statusName != QLatin1String("revoked");
	}
	d->copyButton->setEnabled(canCopy);
	d->revokeButton->setEnabled(canRevoke);
	d->openServiceButton->setEnabled(hasRow);
	d->acceptButton->setEnabled(!d->acceptPending);
}

bool CollabInvitesWidget::createInviteFor(const QString& serviceId,
	ServiceRole role, int ttlSeconds, int maxUses) {
	if (!d->host || serviceId.isEmpty()) {
		emit statusMessage(QStringLiteral("Выберите сервис для приглашения."), true);
		return false;
	}
	QString token;
	QString error;
	if (!d->host->createInvite(serviceId, role, ttlSeconds, maxUses, &token, &error)) {
		emit statusMessage(error.isEmpty()
			? QStringLiteral("Не удалось выдать приглашение.") : error, true);
		return false;
	}
	QGuiApplication::clipboard()->setText(token);
	refresh();
	emit statusMessage(QStringLiteral(
		"Приглашение выдано, токен скопирован в буфер обмена."), false);
	return true;
}

void CollabInvitesWidget::revokeInviteId(const QString& jti) {
	if (!d->host || jti.isEmpty()) {
		return;
	}
	QString error;
	if (!d->host->revokeInvite(jti, &error)) {
		emit statusMessage(error.isEmpty()
			? QStringLiteral("Не удалось отозвать приглашение.") : error, true);
		return;
	}
	refresh();
	emit statusMessage(QStringLiteral("Приглашение отозвано."), false);
}

void CollabInvitesWidget::acceptInviteInput(const QString& address,
	const QString& token) {
	if (!d->host || d->acceptPending) {
		return;
	}
	d->acceptPending = true;
	updateActionButtons();
	QPointer<CollabInvitesWidget> guard(this);
	d->host->acceptInviteAsync(address, token,
		[guard](bool ok, const QString& message) {
			if (!guard) {
				return;
			}
			guard->d->acceptPending = false;
			guard->updateActionButtons();
			if (ok) {
				guard->refresh();
				emit guard->statusMessage(QStringLiteral("Приглашение принято."), false);
			}
			else {
				emit guard->statusMessage(message.isEmpty()
					? QStringLiteral("Не удалось принять приглашение.") : message, true);
			}
		});
}

void CollabInvitesWidget::createInviteDialog() {
	if (!d->host || d->host->services().isEmpty()) {
		emit statusMessage(QStringLiteral("На этом узле нет своих сервисов."), true);
		return;
	}
	QDialog dialog(this);
	dialog.setWindowTitle(QStringLiteral("Новое приглашение"));
	auto* layout = new QFormLayout(&dialog);

	auto* serviceCombo = new QComboBox(&dialog);
	serviceCombo->setObjectName(QStringLiteral("CollabInviteCreateService"));
	for (const auto& descriptor : d->host->services()) {
		serviceCombo->addItem(descriptor.name.isEmpty() ? descriptor.id : descriptor.name,
			descriptor.id);
	}
	const int preselect = serviceCombo->findData(d->filterServiceId);
	serviceCombo->setCurrentIndex(preselect >= 0 ? preselect : 0);
	layout->addRow(QStringLiteral("Сервис"), serviceCombo);

	auto* roleCombo = new QComboBox(&dialog);
	roleCombo->setObjectName(QStringLiteral("CollabInviteCreateRole"));
	roleCombo->addItem(QStringLiteral("Гость"), QStringLiteral("guest"));
	roleCombo->addItem(QStringLiteral("Участник"), QStringLiteral("member"));
	roleCombo->addItem(QStringLiteral("Модератор"), QStringLiteral("moderator"));
	roleCombo->setCurrentIndex(1);
	layout->addRow(QStringLiteral("Роль"), roleCombo);

	auto* ttlSpin = new QSpinBox(&dialog);
	ttlSpin->setObjectName(QStringLiteral("CollabInviteCreateTtl"));
	ttlSpin->setRange(1, 7 * 24 * 60);
	ttlSpin->setValue(60);
	ttlSpin->setSuffix(QStringLiteral(" мин."));
	layout->addRow(QStringLiteral("Срок действия"), ttlSpin);

	auto* usesSpin = new QSpinBox(&dialog);
	usesSpin->setObjectName(QStringLiteral("CollabInviteCreateUses"));
	usesSpin->setRange(1, 100);
	usesSpin->setValue(1);
	layout->addRow(QStringLiteral("Число использований"), usesSpin);

	auto* buttons = new QDialogButtonBox(
		QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
	connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	layout->addRow(buttons);

	if (dialog.exec() != QDialog::Accepted) {
		return;
	}
	const auto role = serviceRoleFromName(roleCombo->currentData().toString());
	if (!role) {
		return;
	}
	createInviteFor(serviceCombo->currentData().toString(), *role,
		ttlSpin->value() * 60, usesSpin->value());
}

void CollabInvitesWidget::acceptInviteDialog() {
	QDialog dialog(this);
	dialog.setWindowTitle(QStringLiteral("Принять приглашение"));
	auto* layout = new QFormLayout(&dialog);

	auto* addressEdit = new QLineEdit(&dialog);
	addressEdit->setObjectName(QStringLiteral("CollabInviteAcceptAddress"));
	addressEdit->setPlaceholderText(QStringLiteral("host:port"));
	layout->addRow(QStringLiteral("Адрес сервера"), addressEdit);

	auto* tokenEdit = new QPlainTextEdit(&dialog);
	tokenEdit->setObjectName(QStringLiteral("CollabInviteAcceptToken"));
	tokenEdit->setPlaceholderText(QStringLiteral("Токен приглашения"));
	layout->addRow(QStringLiteral("Токен"), tokenEdit);

	auto* buttons = new QDialogButtonBox(
		QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
	connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	layout->addRow(buttons);

	if (dialog.exec() != QDialog::Accepted) {
		return;
	}
	acceptInviteInput(addressEdit->text(), tokenEdit->toPlainText());
}
