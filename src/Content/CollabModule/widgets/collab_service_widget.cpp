#include "Content/CollabModule/widgets/collab_service_widget.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/services/collab_names_service.h"
#include "Content/CollabModule/widgets/access_rules_editor.h"
#include "Libs/Collab/catalog/service_descriptor.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDateTime>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

class CollabServiceWidget::Private {
public:
	CollabHostService* host = nullptr;
	QString serviceId;
	QLabel* idValue = nullptr;
	QLineEdit* nameEdit = nullptr;
	QCheckBox* enabledCheck = nullptr;
	QComboBox* portModeCombo = nullptr;
	QSpinBox* portSpin = nullptr;
	QComboBox* visibilityCombo = nullptr;
	QComboBox* trustCombo = nullptr;
	QListWidget* documentsList = nullptr;
	QListWidget* participantsList = nullptr;
	QListWidget* guestsList = nullptr;
	QListWidget* chatList = nullptr;
	QLineEdit* chatEdit = nullptr;
	QPushButton* approveGuestButton = nullptr;
	QPushButton* denyGuestButton = nullptr;
	QString presenceDocumentId;
	QLabel* revisionValue = nullptr;
	bool updating = false;
	bool canManage = false;
};

CollabServiceWidget::CollabServiceWidget(CollabHostService* host,
	const QString& serviceId, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->host = host;
	d->serviceId = serviceId;

	auto* form = new QFormLayout();
	d->idValue = new QLabel(serviceId, this);
	d->idValue->setTextInteractionFlags(Qt::TextSelectableByMouse);
	d->nameEdit = new QLineEdit(this);
	d->enabledCheck = new QCheckBox(QStringLiteral("Включён"), this);
	d->portModeCombo = new QComboBox(this);
	d->portModeCombo->addItem(QStringLiteral("Порт узла"), QStringLiteral("inherit"));
	d->portModeCombo->addItem(QStringLiteral("Фиксированный"), QStringLiteral("fixed"));
	d->portModeCombo->addItem(QStringLiteral("Автоматический"), QStringLiteral("auto"));
	d->portSpin = new QSpinBox(this);
	d->portSpin->setRange(0, 65535);
	auto* portRow = new QHBoxLayout();
	portRow->addWidget(d->portModeCombo);
	portRow->addWidget(d->portSpin);
	d->visibilityCombo = new QComboBox(this);
	d->visibilityCombo->addItem(QStringLiteral("В каталоге"), QStringLiteral("listed"));
	d->visibilityCombo->addItem(QStringLiteral("Приватный"), QStringLiteral("private"));
	d->visibilityCombo->addItem(QStringLiteral("По приглашению"), QStringLiteral("invite"));
	d->trustCombo = new QComboBox(this);
	d->trustCombo->addItem(QStringLiteral("Открыто"), QStringLiteral("open"));
	d->trustCombo->addItem(QStringLiteral("Гостевая комната"), QStringLiteral("guest-room"));
	d->trustCombo->addItem(QStringLiteral("Строгое подтверждение"), QStringLiteral("approval"));
	d->documentsList = new QListWidget(this);
	d->participantsList = new QListWidget(this);
	d->guestsList = new QListWidget(this);
	d->chatList = new QListWidget(this);
	d->chatEdit = new QLineEdit(this);
	d->chatEdit->setPlaceholderText(QStringLiteral("Сообщение…"));
	d->revisionValue = new QLabel(this);

	form->addRow(QStringLiteral("ID"), d->idValue);
	form->addRow(QStringLiteral("Имя"), d->nameEdit);
	form->addRow(QString(), d->enabledCheck);
	form->addRow(QStringLiteral("Порт"), portRow);
	form->addRow(QStringLiteral("Видимость"), d->visibilityCombo);
	form->addRow(QStringLiteral("Доверие"), d->trustCombo);
	form->addRow(QStringLiteral("Документы"), d->documentsList);
	form->addRow(QStringLiteral("Участники"), d->participantsList);
	form->addRow(QStringLiteral("Гостевая комната"), d->guestsList);
	form->addRow(QStringLiteral("Чат"), d->chatList);
	form->addRow(QStringLiteral("Ревизия"), d->revisionValue);

	auto* saveButton = new QPushButton(QStringLiteral("Сохранить"), this);
	auto* accessButton = new QPushButton(QStringLiteral("Права доступа…"), this);
	auto* auditButton = new QPushButton(QStringLiteral("Аудит…"), this);
	d->approveGuestButton = new QPushButton(QStringLiteral("Принять гостя"), this);
	d->denyGuestButton = new QPushButton(QStringLiteral("Отклонить"), this);
	auto* chatSendButton = new QPushButton(QStringLiteral("Отправить"), this);
	auto* chatRow = new QHBoxLayout();
	chatRow->addWidget(d->chatEdit);
	chatRow->addWidget(chatSendButton);
	auto* buttons = new QHBoxLayout();
	buttons->addWidget(saveButton);
	buttons->addWidget(accessButton);
	buttons->addWidget(auditButton);
	buttons->addWidget(d->approveGuestButton);
	buttons->addWidget(d->denyGuestButton);
	buttons->addStretch(1);
	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addLayout(form);
	layout->addLayout(chatRow);
	layout->addLayout(buttons);
	layout->addStretch(1);

	connect(saveButton, &QPushButton::clicked, this, &CollabServiceWidget::save);
	connect(accessButton, &QPushButton::clicked, this,
		&CollabServiceWidget::openAccessEditor);
	connect(auditButton, &QPushButton::clicked, this,
		&CollabServiceWidget::openAudit);
	connect(d->approveGuestButton, &QPushButton::clicked, this,
		&CollabServiceWidget::approveSelectedGuest);
	connect(d->denyGuestButton, &QPushButton::clicked, this,
		&CollabServiceWidget::denySelectedGuest);
	connect(chatSendButton, &QPushButton::clicked, this,
		&CollabServiceWidget::sendChat);
	connect(d->chatEdit, &QLineEdit::returnPressed, this,
		&CollabServiceWidget::sendChat);
	connect(d->participantsList, &QListWidget::itemDoubleClicked, this,
		[this](QListWidgetItem*) { renameSelectedParticipant(); });
	connect(d->portModeCombo, &QComboBox::currentIndexChanged, this,
		[this](int) { onPortModeChanged(); });
	if (host) {
		connect(host, &CollabHostService::servicesChanged, this,
			&CollabServiceWidget::refresh);
		connect(host, &CollabHostService::presenceChanged, this,
			[this](const QString& service, const QString&) {
				if (service == d->serviceId) {
					refreshPresence();
				}
		});
		connect(host, &CollabHostService::guestChanged, this,
			[this](const QString& service) {
				if (service == d->serviceId) {
					refreshGuests();
				}
			});
		connect(host, &CollabHostService::chatMessageReceived, this,
			[this](const QString& service, const ChatMessage&) {
				if (service == d->serviceId) {
					refreshChat();
				}
			});
		if (host->names()) {
			connect(host->names(), &CollabNamesService::aliasesChanged, this,
				&CollabServiceWidget::refreshPresence);
		}
	}
	refresh();
}

CollabServiceWidget::~CollabServiceWidget() = default;

QString CollabServiceWidget::serviceId() const {
	return d->serviceId;
}

void CollabServiceWidget::onPortModeChanged() {
	const QString mode = d->portModeCombo->currentData().toString();
	d->portSpin->setEnabled(mode == QStringLiteral("fixed"));
}

void CollabServiceWidget::refresh() {
	if (!d->host) {
		return;
	}
	const auto descriptor = d->host->service(d->serviceId);
	d->updating = true;
	if (!descriptor) {
		d->nameEdit->clear();
		d->enabledCheck->setChecked(false);
		d->portModeCombo->setEnabled(false);
		d->portSpin->setEnabled(false);
		d->visibilityCombo->setEnabled(false);
		d->documentsList->clear();
		d->nameEdit->setEnabled(false);
		d->enabledCheck->setEnabled(false);
		d->revisionValue->setText(QStringLiteral("сервис не найден"));
		d->updating = false;
		return;
	}

	d->nameEdit->setEnabled(true);
	d->enabledCheck->setEnabled(true);
	d->portModeCombo->setEnabled(true);
	d->visibilityCombo->setEnabled(true);
	d->canManage = d->host->canModerate(d->serviceId, QString());
	d->trustCombo->setEnabled(d->canManage);
	d->nameEdit->setText(descriptor->name);
	d->enabledCheck->setChecked(descriptor->enabled);
	const QString mode = servicePortModeName(descriptor->portMode);
	const int modeIndex = d->portModeCombo->findData(mode);
	d->portModeCombo->setCurrentIndex(modeIndex >= 0 ? modeIndex : 0);
	d->portSpin->setValue(static_cast<int>(descriptor->port));
	d->portSpin->setEnabled(descriptor->portMode == ServicePortMode::Fixed);
	const int visibilityIndex = d->visibilityCombo->findData(
		serviceVisibilityName(descriptor->visibility));
	d->visibilityCombo->setCurrentIndex(visibilityIndex >= 0 ? visibilityIndex : 0);
	const int trustIndex = d->trustCombo->findData(
		serviceTrustModeName(descriptor->trustMode));
	d->trustCombo->setCurrentIndex(trustIndex >= 0 ? trustIndex : 1);
	d->documentsList->clear();
	for (const auto& document : descriptor->documents) {
		d->documentsList->addItem(QStringLiteral("%1 — %2 (%3)")
			.arg(document.title, document.documentClass, document.id));
	}
	d->revisionValue->setText(QStringLiteral("%1, политика %2, эпоха %3")
		.arg(descriptor->revision)
		.arg(descriptor->policyRevision)
		.arg(descriptor->authority.epoch));
	d->updating = false;
	refreshPresence();
	refreshGuests();
	refreshChat();
}

void CollabServiceWidget::save() {
	if (!d->host) {
		return;
	}
	const auto existing = d->host->service(d->serviceId);
	if (!existing) {
		emit statusMessage(QStringLiteral("Сервис не найден."), true);
		return;
	}
	ServiceDescriptor updated = *existing;
	updated.name = d->nameEdit->text().trimmed();
	if (updated.name.isEmpty()) {
		emit statusMessage(QStringLiteral("Имя сервиса не может быть пустым."), true);
		return;
	}
	updated.enabled = d->enabledCheck->isChecked();
	const QString modeName = d->portModeCombo->currentData().toString();
	const auto mode = servicePortModeFromName(modeName);
	if (mode) {
		updated.portMode = *mode;
	}
	updated.port = static_cast<quint16>(d->portSpin->value());
	if (updated.portMode == ServicePortMode::Fixed && updated.port == 0) {
		emit statusMessage(QStringLiteral("Для фиксированного порта нужен номер."), true);
		return;
	}
	const QString visibilityName = d->visibilityCombo->currentData().toString();
	const auto visibility = serviceVisibilityFromName(visibilityName);
	if (visibility) {
		updated.visibility = *visibility;
	}
	const auto trust = serviceTrustModeFromName(
		d->trustCombo->currentData().toString());
	if (trust) {
		updated.trustMode = *trust;
	}

	QString error;
	if (!d->host->updateService(updated, &error)) {
		emit statusMessage(QStringLiteral("Сервис не сохранён: %1").arg(error), true);
		return;
	}
	emit statusMessage(QStringLiteral("Сервис сохранён."), false);
	refresh();
}

void CollabServiceWidget::openAccessEditor() {
	if (!d->host) {
		return;
	}
	QDialog dialog(this);
	dialog.setWindowTitle(QStringLiteral("Права сервиса"));
	auto* layout = new QVBoxLayout(&dialog);
	auto* editor = new AccessRulesEditor(d->host, d->serviceId, &dialog);
	layout->addWidget(editor);
	connect(editor, &AccessRulesEditor::statusMessage, this,
		&CollabServiceWidget::statusMessage);
	dialog.resize(760, 460);
	dialog.exec();
}

void CollabServiceWidget::openAudit() {
	if (!d->host) {
		return;
	}
	QDialog dialog(this);
	dialog.setWindowTitle(QStringLiteral("Аудит сервиса"));
	auto* layout = new QVBoxLayout(&dialog);
	auto* table = new QTableWidget(&dialog);
	table->setColumnCount(5);
	table->setHorizontalHeaderLabels({ QStringLiteral("Время"),
		QStringLiteral("Кто"), QStringLiteral("Действие"),
		QStringLiteral("Цель"), QStringLiteral("Детали") });
	table->horizontalHeader()->setStretchLastSection(true);
	table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	table->setSelectionBehavior(QAbstractItemView::SelectRows);
	const auto entries = d->host->audit(d->serviceId, 200);
	table->setRowCount(entries.size());
	for (int row = 0; row < entries.size(); row++) {
		const auto& entry = entries.at(row);
		table->setItem(row, 0, new QTableWidgetItem(
			QDateTime::fromMSecsSinceEpoch(entry.timestampMs)
				.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))));
		table->setItem(row, 1, new QTableWidgetItem(entry.actor));
		table->setItem(row, 2, new QTableWidgetItem(entry.action));
		table->setItem(row, 3, new QTableWidgetItem(entry.target));
		table->setItem(row, 4, new QTableWidgetItem(entry.details));
	}
	table->resizeColumnsToContents();
	layout->addWidget(table);
	dialog.resize(760, 420);
	dialog.exec();
}

void CollabServiceWidget::refreshGuests() {
	if (!d->host || !d->guestsList) {
		return;
	}
	d->guestsList->clear();
	for (const auto& guest : d->host->pendingGuests(d->serviceId)) {
		auto* item = new QListWidgetItem(QStringLiteral("%1 (%2)")
			.arg(guest.displayName, guest.subject), d->guestsList);
		item->setData(Qt::UserRole, guest.peer.toHex());
	}
	const bool enabled = d->canManage && d->guestsList->count() > 0;
	d->approveGuestButton->setEnabled(enabled);
	d->denyGuestButton->setEnabled(enabled);
}

void CollabServiceWidget::approveSelectedGuest() {
	if (!d->host || !d->guestsList) {
		return;
	}
	const auto* item = d->guestsList->currentItem();
	if (!item) {
		return;
	}
	bool ok = false;
	const QString roleName = QInputDialog::getItem(this,
		QStringLiteral("Принять гостя"), QStringLiteral("Роль:"),
		{ QStringLiteral("guest"), QStringLiteral("member"),
			QStringLiteral("moderator") }, 1, false, &ok);
	if (!ok) {
		return;
	}
	const auto role = serviceRoleFromName(roleName);
	if (!role) {
		return;
	}
	QString error;
	if (!d->host->approveGuest(d->serviceId,
		QByteArray::fromHex(item->data(Qt::UserRole).toByteArray()), *role,
		&error)) {
		emit statusMessage(QStringLiteral("Гость не принят: %1").arg(error), true);
		return;
	}
	emit statusMessage(QStringLiteral("Гость принят."), false);
	refreshGuests();
}

void CollabServiceWidget::denySelectedGuest() {
	if (!d->host || !d->guestsList) {
		return;
	}
	const auto* item = d->guestsList->currentItem();
	if (!item) {
		return;
	}
	QString error;
	if (!d->host->denyGuest(d->serviceId,
		QByteArray::fromHex(item->data(Qt::UserRole).toByteArray()),
		QStringLiteral("Отклонено владельцем."), &error)) {
		emit statusMessage(QStringLiteral("Гость не отклонён: %1").arg(error), true);
		return;
	}
	emit statusMessage(QStringLiteral("Гость отклонён."), false);
	refreshGuests();
}

void CollabServiceWidget::refreshChat() {
	if (!d->host || !d->chatList) {
		return;
	}
	d->chatList->clear();
	const auto messages = d->host->chatHistory(d->serviceId, 200);
	for (const auto& message : messages) {
		const QString author = message.authorName.isEmpty()
			? message.author : message.authorName;
		d->chatList->addItem(QStringLiteral("%1  %2")
			.arg(QDateTime::fromMSecsSinceEpoch(message.timestampMs)
				.toString(QStringLiteral("HH:mm")), author)
			+ QStringLiteral(": ") + message.text);
	}
	d->chatList->scrollToBottom();
}

void CollabServiceWidget::sendChat() {
	if (!d->host || !d->chatEdit) {
		return;
	}
	const QString text = d->chatEdit->text().trimmed();
	if (text.isEmpty()) {
		return;
	}
	QString error;
	if (!d->host->sendChat(d->serviceId, text, &error)) {
		emit statusMessage(QStringLiteral("Чат: %1").arg(error), true);
		return;
	}
	d->chatEdit->clear();
	refreshChat();
}

void CollabServiceWidget::refreshPresence() {
	if (!d->host || !d->participantsList) {
		return;
	}
	d->participantsList->clear();
	const auto descriptor = d->host->service(d->serviceId);
	if (!descriptor || descriptor->documents.isEmpty()) {
		d->presenceDocumentId.clear();
		return;
	}
	d->presenceDocumentId = descriptor->documents.first().id;
	auto* names = d->host->names();
	for (const auto& presence : d->host->presence(d->serviceId,
		d->presenceDocumentId)) {
		const QByteArray peerId = QByteArray::fromHex(presence.peerId.toLatin1());
		const QString subject = d->host->subjectForPeer(peerId);
		const QString name = names
			? names->displayName(subject, presence.name)
			: (presence.name.isEmpty()
				? QStringLiteral("Участник %1").arg(presence.peerId.left(4))
				: presence.name);
		const QString tool = presence.tool.isEmpty()
			? QStringLiteral("—") : presence.tool;
		auto* item = new QListWidgetItem(QStringLiteral("%1 — %2 (%3; %4)")
			.arg(name, tool)
			.arg(presence.boardCursor.x(), 0, 'f', 1)
			.arg(presence.boardCursor.y(), 0, 'f', 1), d->participantsList);
		item->setData(Qt::UserRole, subject);
	}
}

void CollabServiceWidget::renameSelectedParticipant() {
	if (!d->host || !d->host->names() || !d->participantsList) {
		return;
	}
	const auto* item = d->participantsList->currentItem();
	if (!item) {
		return;
	}
	const QString subject = item->data(Qt::UserRole).toString();
	if (subject.isEmpty()) {
		return;
	}
	bool accepted = false;
	const QString alias = QInputDialog::getText(this,
		QStringLiteral("Локальное имя"), QStringLiteral("Как называть участника:"),
		QLineEdit::Normal, d->host->names()->alias(subject), &accepted);
	if (!accepted) {
		return;
	}
	QString error;
	if (!d->host->names()->setAlias(subject, alias, &error)) {
		emit statusMessage(QStringLiteral("Локальное имя не сохранено: %1").arg(error),
			true);
		return;
	}
	emit statusMessage(QStringLiteral("Локальное имя сохранено."), false);
	refreshPresence();
}
