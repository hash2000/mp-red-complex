#include "Content/CollabModule/widgets/collab_service_widget.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/services/collab_names_service.h"
#include "Content/CollabModule/widgets/access_rules_editor.h"
#include "Libs/Collab/catalog/service_descriptor.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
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
	QListWidget* documentsList = nullptr;
	QListWidget* participantsList = nullptr;
	QString presenceDocumentId;
	QLabel* revisionValue = nullptr;
	bool updating = false;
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
	d->documentsList = new QListWidget(this);
	d->participantsList = new QListWidget(this);
	d->revisionValue = new QLabel(this);

	form->addRow(QStringLiteral("ID"), d->idValue);
	form->addRow(QStringLiteral("Имя"), d->nameEdit);
	form->addRow(QString(), d->enabledCheck);
	form->addRow(QStringLiteral("Порт"), portRow);
	form->addRow(QStringLiteral("Видимость"), d->visibilityCombo);
	form->addRow(QStringLiteral("Документы"), d->documentsList);
	form->addRow(QStringLiteral("Участники"), d->participantsList);
	form->addRow(QStringLiteral("Ревизия"), d->revisionValue);

	auto* saveButton = new QPushButton(QStringLiteral("Сохранить"), this);
	auto* accessButton = new QPushButton(QStringLiteral("Права доступа…"), this);
	auto* buttons = new QHBoxLayout();
	buttons->addWidget(saveButton);
	buttons->addWidget(accessButton);
	buttons->addStretch(1);
	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addLayout(form);
	layout->addLayout(buttons);
	layout->addStretch(1);

	connect(saveButton, &QPushButton::clicked, this, &CollabServiceWidget::save);
	connect(accessButton, &QPushButton::clicked, this,
		&CollabServiceWidget::openAccessEditor);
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
