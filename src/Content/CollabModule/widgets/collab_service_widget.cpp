#include "Content/CollabModule/widgets/collab_service_widget.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/services/collab_names_service.h"
#include "Libs/BaseWidgets/properties/properties_list_widget.h"
#include "Libs/Collab/catalog/service_descriptor.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHash>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QVBoxLayout>

#include <algorithm>

class CollabServiceWidget::Private {
public:
	CollabHostService* host = nullptr;
	QString serviceId;
	QLabel* idValue = nullptr;
	QLineEdit* nameEdit = nullptr;
	QComboBox* portModeCombo = nullptr;
	QSpinBox* portSpin = nullptr;
	QComboBox* visibilityCombo = nullptr;
	QComboBox* trustCombo = nullptr;
	QCheckBox* lobbyVisible = nullptr;
	QGroupBox* authorityBox = nullptr;
	QLabel* authoritySummary = nullptr;
	QListWidget* successorsList = nullptr;
	QComboBox* successorModeCombo = nullptr;
	QLineEdit* successorSubjectEdit = nullptr;
	QWidget* standbyOfferRow = nullptr;
	QLabel* standbyOfferLabel = nullptr;
	QWidget* handbackOfferRow = nullptr;
	QLabel* handbackOfferLabel = nullptr;
	QListWidget* members = nullptr;
	PropertiesListWidget* rights = nullptr;
	QLabel* rightsDescription = nullptr;
	QString rightsSubject;
	QVector<RightDeclaration> declarations;
	QHash<QString, QVariant> values;
	QVector<RightDeclaration> pendingDeclarations;
	QHash<QString, QVariant> pendingValues;
	QString pendingSubject;
	bool hasPendingRights = false;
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
	d->lobbyVisible = new QCheckBox(QStringLiteral("Показывать в коридоре"), this);
	form->addRow(QStringLiteral("ID"), d->idValue);
	form->addRow(QStringLiteral("Имя"), d->nameEdit);
	form->addRow(QStringLiteral("Порт"), portRow);
	form->addRow(QStringLiteral("Видимость"), d->visibilityCombo);
	form->addRow(QStringLiteral("Доверие"), d->trustCombo);
	form->addRow(QString(), d->lobbyVisible);

	auto* settingsBox = new QGroupBox(QStringLiteral("Настройки сервиса"), this);
	settingsBox->setObjectName(QStringLiteral("CollabServiceSettingsBox"));
	auto* settingsLayout = new QVBoxLayout(settingsBox);
	settingsLayout->addLayout(form);
	auto* settingsSave = new QPushButton(QStringLiteral("💾"), settingsBox);
	settingsSave->setObjectName(QStringLiteral("CollabServiceIconButton"));
	settingsSave->setToolTip(QStringLiteral("Сохранить настройки сервиса"));
	settingsSave->setAccessibleName(QStringLiteral("Сохранить настройки"));
	settingsLayout->addWidget(settingsSave, 0, Qt::AlignRight);

	d->members = new QListWidget(this);
	d->members->setSelectionMode(QAbstractItemView::SingleSelection);
	d->rights = new PropertiesListWidget(this);
	d->rights->setHeaderVisible(false);
	d->rights->setScrollable(true);
	d->rightsDescription = new QLabel(this);
	d->rightsDescription->setWordWrap(true);
	d->rightsDescription->setMinimumHeight(48);
	auto* rightsPane = new QWidget(this);
	auto* rightsLayout = new QVBoxLayout(rightsPane);
	rightsLayout->setContentsMargins(0, 0, 0, 0);
	rightsLayout->addWidget(d->rights, 1);
	rightsLayout->addWidget(d->rightsDescription);

	auto* splitter = new QSplitter(Qt::Vertical, this);
	splitter->addWidget(d->members);
	splitter->addWidget(rightsPane);
	splitter->setStretchFactor(0, 1);
	splitter->setStretchFactor(1, 2);

	auto* sideButtons = new QWidget(this);
	sideButtons->setObjectName(QStringLiteral("CollabServiceSideButtons"));
	auto* sideLayout = new QVBoxLayout(sideButtons);
	sideLayout->setContentsMargins(4, 0, 0, 0);
	sideLayout->setSpacing(4);
	auto* saveIcon = new QPushButton(QStringLiteral("💾"), sideButtons);
	saveIcon->setObjectName(QStringLiteral("CollabServiceIconButton"));
	saveIcon->setToolTip(QStringLiteral("Сохранить настройки и права"));
	auto* cancelIcon = new QPushButton(QStringLiteral("↩"), sideButtons);
	cancelIcon->setObjectName(QStringLiteral("CollabServiceIconButton"));
	cancelIcon->setToolTip(QStringLiteral("Отменить изменения"));
	sideLayout->addStretch(1);
	sideLayout->addWidget(saveIcon);
	sideLayout->addWidget(cancelIcon);

	auto* memberArea = new QWidget(this);
	auto* memberLayout = new QHBoxLayout(memberArea);
	memberLayout->setContentsMargins(0, 0, 0, 0);
	memberLayout->addWidget(splitter, 1);
	memberLayout->addWidget(sideButtons);
	form->addRow(QStringLiteral("Участники / права"), memberArea);

	auto* documentButton = new QPushButton(QStringLiteral("Открыть документ"), this);
	auto* guestButton = new QPushButton(QStringLiteral("Гостевая комната"), this);
	auto* auditButton = new QPushButton(QStringLiteral("Аудит"), this);
	auto* invitesButton = new QPushButton(QStringLiteral("Приглашения"), this);
	invitesButton->setToolTip(QStringLiteral("Выданные приглашения сервиса и их статусы"));
	auto* ejectButton = new QPushButton(QStringLiteral("🚪 Выгнать всех"), this);
	ejectButton->setToolTip(QStringLiteral(
		"Исключить из комнаты всех, кроме администраторов и модераторов"));
	auto* buttons = new QHBoxLayout();
	buttons->addWidget(documentButton);
	buttons->addWidget(guestButton);
	buttons->addWidget(auditButton);
	buttons->addWidget(invitesButton);
	buttons->addWidget(ejectButton);
	buttons->addStretch(1);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(settingsBox);
	auto* authorityBox = new QGroupBox(QStringLiteral("Резерв и ведущий"), this);
	authorityBox->setObjectName(QStringLiteral("CollabAuthorityBox"));
	authorityBox->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Maximum);
	d->authorityBox = authorityBox;
	auto* authLayout = new QVBoxLayout(authorityBox);
	d->authoritySummary = new QLabel(authorityBox);
	d->authoritySummary->setObjectName(QStringLiteral("CollabAuthoritySummary"));
	d->authoritySummary->setWordWrap(true);
	d->authoritySummary->setMinimumWidth(0);
	d->authoritySummary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	authLayout->addWidget(d->authoritySummary);

	d->successorsList = new QListWidget(authorityBox);
	d->successorsList->setObjectName(QStringLiteral("CollabSuccessorsList"));
	d->successorsList->setMaximumHeight(96);
	d->successorsList->setMinimumWidth(0);
	d->successorsList->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	authLayout->addWidget(d->successorsList);

	auto* standbyOfferRow = new QWidget(authorityBox);
	standbyOfferRow->setObjectName(QStringLiteral("CollabStandbyOfferRow"));
	auto* standbyOfferLayout = new QVBoxLayout(standbyOfferRow);
	standbyOfferLayout->setContentsMargins(0, 0, 0, 0);
	d->standbyOfferLabel = new QLabel(standbyOfferRow);
	d->standbyOfferLabel->setWordWrap(true);
	d->standbyOfferLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	standbyOfferLayout->addWidget(d->standbyOfferLabel);
	auto* offerButtons = new QHBoxLayout();
	auto* offerNow = new QPushButton(QStringLiteral("Сейчас"), standbyOfferRow);
	offerNow->setObjectName(QStringLiteral("CollabStandbyNowButton"));
	auto* offerAlways = new QPushButton(QStringLiteral("Всегда"), standbyOfferRow);
	offerAlways->setObjectName(QStringLiteral("CollabStandbyAlwaysButton"));
	auto* offerNo = new QPushButton(QStringLiteral("Нет"), standbyOfferRow);
	offerNo->setObjectName(QStringLiteral("CollabStandbyNoButton"));
	offerButtons->addWidget(offerNow);
	offerButtons->addWidget(offerAlways);
	offerButtons->addWidget(offerNo);
	offerButtons->addStretch(1);
	standbyOfferLayout->addLayout(offerButtons);
	authLayout->addWidget(standbyOfferRow);
	d->standbyOfferRow = standbyOfferRow;

	auto* handbackOfferRow = new QWidget(authorityBox);
	handbackOfferRow->setObjectName(QStringLiteral("CollabHandbackOfferRow"));
	auto* handbackOfferLayout = new QVBoxLayout(handbackOfferRow);
	handbackOfferLayout->setContentsMargins(0, 0, 0, 0);
	d->handbackOfferLabel = new QLabel(QStringLiteral(
		"Владелец просит вернуть полномочия."), handbackOfferRow);
	d->handbackOfferLabel->setWordWrap(true);
	d->handbackOfferLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	handbackOfferLayout->addWidget(d->handbackOfferLabel);
	auto* hbButtons = new QHBoxLayout();
	auto* hbAccept = new QPushButton(QStringLiteral("Вернуть владельцу"), handbackOfferRow);
	hbAccept->setObjectName(QStringLiteral("CollabHandbackAcceptButton"));
	auto* hbDecline = new QPushButton(QStringLiteral("Оставить как есть"), handbackOfferRow);
	hbDecline->setObjectName(QStringLiteral("CollabHandbackDeclineButton"));
	hbButtons->addWidget(hbAccept);
	hbButtons->addWidget(hbDecline);
	hbButtons->addStretch(1);
	handbackOfferLayout->addLayout(hbButtons);
	authLayout->addWidget(handbackOfferRow);
	d->handbackOfferRow = handbackOfferRow;

	auto* addRow = new QHBoxLayout();
	d->successorSubjectEdit = new QLineEdit(authorityBox);
	d->successorSubjectEdit->setObjectName(QStringLiteral("CollabSuccessorSubjectEdit"));
	d->successorSubjectEdit->setPlaceholderText(QStringLiteral("user:<hash> заместителя (пусто — из участников)"));
	d->successorSubjectEdit->setMinimumWidth(0);
	d->successorSubjectEdit->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	d->successorModeCombo = new QComboBox(authorityBox);
	d->successorModeCombo->setObjectName(QStringLiteral("CollabSuccessorModeCombo"));
	d->successorModeCombo->addItem(QStringLiteral("hot"), QStringLiteral("hot"));
	d->successorModeCombo->addItem(QStringLiteral("cold"), QStringLiteral("cold"));
	auto* addSuccButton = new QPushButton(QStringLiteral("Добавить"), authorityBox);
	addSuccButton->setObjectName(QStringLiteral("CollabAddSuccessorButton"));
	addRow->addWidget(d->successorSubjectEdit, 1);
	addRow->addWidget(d->successorModeCombo);
	addRow->addWidget(addSuccButton);
	authLayout->addLayout(addRow);

	auto* controlRow = new QHBoxLayout();
	auto* upButton = new QPushButton(QStringLiteral("↑"), authorityBox);
	upButton->setObjectName(QStringLiteral("CollabSuccessorUpButton"));
	upButton->setFixedWidth(32);
	auto* downButton = new QPushButton(QStringLiteral("↓"), authorityBox);
	downButton->setObjectName(QStringLiteral("CollabSuccessorDownButton"));
	downButton->setFixedWidth(32);
	auto* removeButton = new QPushButton(QStringLiteral("Удалить"), authorityBox);
	removeButton->setObjectName(QStringLiteral("CollabRemoveSuccessorButton"));
	auto* transferButton = new QPushButton(QStringLiteral("Передать полномочия…"), authorityBox);
	transferButton->setObjectName(QStringLiteral("CollabTransferAuthorityButton"));
	auto* handbackButton = new QPushButton(QStringLiteral("Запросить возврат"), authorityBox);
	handbackButton->setObjectName(QStringLiteral("CollabRequestHandbackButton"));
	controlRow->addWidget(upButton);
	controlRow->addWidget(downButton);
	controlRow->addWidget(removeButton);
	controlRow->addWidget(transferButton);
	controlRow->addWidget(handbackButton);
	controlRow->addStretch(1);
	authLayout->addLayout(controlRow);
	layout->addWidget(authorityBox);
	layout->addLayout(buttons);

	connect(settingsSave, &QPushButton::clicked, this, [this] { save(); });
	connect(offerNow, &QPushButton::clicked, this, [this] {
		if (!d->host) { return; }
		QString error;
		if (!d->host->respondToStandbyOffer(d->serviceId, true, false, &error)) {
			emit statusMessage(error, true);
		}
	});
	connect(offerAlways, &QPushButton::clicked, this, [this] {
		if (!d->host) { return; }
		QString error;
		if (!d->host->respondToStandbyOffer(d->serviceId, true, true, &error)) {
			emit statusMessage(error, true);
		}
	});
	connect(offerNo, &QPushButton::clicked, this, [this] {
		if (!d->host) { return; }
		QString error;
		if (!d->host->respondToStandbyOffer(d->serviceId, false, false, &error)) {
			emit statusMessage(error, true);
		}
	});
	connect(hbAccept, &QPushButton::clicked, this, [this] {
		if (!d->host) { return; }
		QString error;
		if (!d->host->respondToHandback(d->serviceId, true, &error)) {
			emit statusMessage(error, true);
		}
	});
	connect(hbDecline, &QPushButton::clicked, this, [this] {
		if (!d->host) { return; }
		QString error;
		if (!d->host->respondToHandback(d->serviceId, false, &error)) {
			emit statusMessage(error, true);
		}
	});
	connect(addSuccButton, &QPushButton::clicked, this, [this] {
		if (!d->host) { return; }
		QString subject = d->successorSubjectEdit->text().trimmed();
		if (subject.isEmpty() && d->members->currentItem()) {
			subject = d->members->currentItem()->data(Qt::UserRole).toString();
		}
		if (subject == QLatin1String("all")) {
			subject.clear();
		}
		QString error;
		const int priority = d->successorsList->count();
		if (!d->host->addSuccessor(d->serviceId, subject, priority,
			d->successorModeCombo->currentData().toString(), &error)) {
			emit statusMessage(error, true);
			return;
		}
		d->successorSubjectEdit->clear();
	});
	connect(removeButton, &QPushButton::clicked, this, [this] {
		if (!d->host || !d->successorsList->currentItem()) { return; }
		QString error;
		if (!d->host->removeSuccessor(d->serviceId,
			d->successorsList->currentItem()->data(Qt::UserRole).toString(), &error)) {
			emit statusMessage(error, true);
		}
	});
	const auto moveSuccessor = [this](int delta) {
		if (!d->host) { return; }
		const auto item = d->successorsList->currentItem();
		const auto descriptor = d->host->service(d->serviceId);
		if (!item || !descriptor) { return; }
		const QString subject = item->data(Qt::UserRole).toString();
		ServiceDescriptor updated = *descriptor;
		if (updated.authority.deputies.isEmpty()) {
			updated.authority.syncDeputiesFromSuccessors();
		}
		int index = -1;
		for (int i = 0; i < updated.authority.deputies.size(); ++i) {
			if (updated.authority.deputies.at(i).subject == subject) { index = i; break; }
		}
		const int target = index + delta;
		if (index < 0 || target < 0 || target >= updated.authority.deputies.size()) { return; }
		updated.authority.deputies.swapItemsAt(index, target);
		updated.authority.syncSuccessorsFromDeputies();
		QString error;
		if (!d->host->updateService(updated, &error)) {
			emit statusMessage(error, true);
			return;
		}
		d->successorsList->setCurrentRow(target);
	};
	connect(upButton, &QPushButton::clicked, this, [moveSuccessor] { moveSuccessor(-1); });
	connect(downButton, &QPushButton::clicked, this, [moveSuccessor] { moveSuccessor(1); });
	connect(transferButton, &QPushButton::clicked, this, [this] {
		if (!d->host) { return; }
		QString target;
		if (d->successorsList->currentItem()) {
			target = d->successorsList->currentItem()->data(Qt::UserRole).toString();
		}
		QString error;
		if (!d->host->transferAuthority(d->serviceId, target, &error)) {
			emit statusMessage(error, true);
		}
		else {
			emit statusMessage(QStringLiteral("Передача полномочий начата."), false);
		}
	});
	connect(handbackButton, &QPushButton::clicked, this, [this] {
		if (!d->host) { return; }
		QString error;
		if (!d->host->requestHandback(d->serviceId, &error)) {
			emit statusMessage(error, true);
		}
	});
	connect(saveIcon, &QPushButton::clicked, this, [this] {
		d->pendingDeclarations = d->declarations;
		d->pendingValues = d->values;
		d->pendingSubject = d->rightsSubject;
		d->hasPendingRights = true;
		if (!save()) {
			d->hasPendingRights = false;
			return;
		}
		applyRights();
	});
	connect(cancelIcon, &QPushButton::clicked, this,
		&CollabServiceWidget::cancelRights);
	connect(documentButton, &QPushButton::clicked, this, [this] {
		const auto descriptor = d->host ? d->host->service(d->serviceId)
			: std::nullopt;
		if (descriptor && !descriptor->document.id.isEmpty()) {
			emit openSharedDocumentRequested(d->serviceId,
				descriptor->document.id);
		}
	});
	connect(guestButton, &QPushButton::clicked, this, [this] {
		emit openGuestRoomRequested(d->serviceId);
	});
	connect(auditButton, &QPushButton::clicked, this, [this] {
		emit openAuditRequested(d->serviceId);
	});
	connect(invitesButton, &QPushButton::clicked, this, [this] {
		emit openInvitesRequested(d->serviceId);
	});
	connect(ejectButton, &QPushButton::clicked, this, [this] {
		if (QMessageBox::question(this, QStringLiteral("Выгнать всех"),
			QStringLiteral("Исключить из комнаты всех, кроме администраторов "
				"и модераторов?")) != QMessageBox::Yes) {
			return;
		}
		QString error;
		if (!d->host->ejectAll(d->serviceId, &error)) {
			emit statusMessage(QStringLiteral("Не удалось выгнать: %1").arg(error),
				true);
			return;
		}
		emit statusMessage(QStringLiteral("Участники исключены."), false);
	});
	connect(d->members, &QListWidget::itemSelectionChanged, this,
		&CollabServiceWidget::loadRights);
	connect(d->rights, &PropertiesListWidget::propertyChanged, this,
		[this](const QString& key, const QVariant& value) {
			if (d->updating) {
				return;
			}
			d->values.insert(key, value);
			updateDescription(key);
		});
	connect(d->rights, &PropertiesListWidget::propertySelected, this,
		[this](const QString& key) {
			if (!d->updating) {
				updateDescription(key);
			}
		});
	connect(d->portModeCombo, &QComboBox::currentIndexChanged, this,
		[this](int) { onPortModeChanged(); });
	if (host) {
		connect(host, &CollabHostService::servicesChanged, this,
			&CollabServiceWidget::refresh);
		connect(host, &CollabHostService::authorityChanged, this,
			[this](const QString& service) {
				if (service == d->serviceId) { refreshAuthoritySection(); }
			});
		connect(host, &CollabHostService::standbyOffered, this,
			[this](const QString& service, const QString&) {
				if (service == d->serviceId) { refreshAuthoritySection(); }
			});
		connect(host, &CollabHostService::handbackRequested, this,
			[this](const QString& service, const QString&) {
				if (service == d->serviceId) { refreshAuthoritySection(); }
			});
		connect(host, &CollabHostService::rolesChanged, this,
			[this](const QString& service) {
				if (service == d->serviceId) {
					refreshMembers();
				}
			});
		if (host->names()) {
			connect(host->names(), &CollabNamesService::aliasesChanged, this,
				&CollabServiceWidget::refreshMembers);
		}
	}
	refresh();
}

CollabServiceWidget::~CollabServiceWidget() = default;

QString CollabServiceWidget::serviceId() const {
	return d->serviceId;
}

void CollabServiceWidget::refreshAuthoritySection() {
	if (!d->host || !d->authorityBox) {
		return;
	}
	d->standbyOfferRow->setVisible(!d->host->pendingStandbyOffer(d->serviceId).isEmpty());
	if (d->standbyOfferRow->isVisible()) {
		const QVariantMap offer = d->host->pendingStandbyOffer(d->serviceId);
		d->standbyOfferLabel->setText(QStringLiteral(
			"Вы назначены заместителем (%1). Держать резервную копию этого сервера?")
			.arg(offer.value(QStringLiteral("mode")).toString()));
	}
	d->handbackOfferRow->setVisible(!d->host->pendingHandbackInfo(d->serviceId).isEmpty());

	const auto state = d->host->authority(d->serviceId);
	const auto descriptor = d->host->service(d->serviceId);
	if (!state.has_value()) {
		d->authoritySummary->setText(QStringLiteral("Состояние авторитета недоступно."));
		return;
	}
	const QString status = authorityStatusName(state->status());
	QString summary = QStringLiteral("Режим: %1 · ведущий %2 · эпоха %3 · кворум %4/%5")
		.arg(status, state->leader().left(8).isEmpty() ? QStringLiteral("—") : state->leader().left(8))
		.arg(state->epoch()).arg(state->quorumSize()).arg(state->members().size());
	if (descriptor && !d->host->isServiceHostedLocally(d->serviceId) && status == QLatin1String("running")) {
		summary = QStringLiteral("Сейчас сервис ведёт другой узел (%1, эпоха %2). ")
			.arg(state->leader().left(8)).arg(state->epoch());
	}
	d->authoritySummary->setText(summary);

	d->successorsList->clear();
	for (const auto& deputy : descriptor ? descriptor->authority.deputies : QVector<ServiceSuccessor>()) {
		const QString text = QStringLiteral("%1. %2 · %3 · %4")
			.arg(deputy.priority + 1).arg(deputy.subject, deputy.mode,
				deputy.accepted ? QStringLiteral("согласен") : QStringLiteral("без согласия"));
		auto* item = new QListWidgetItem(text, d->successorsList);
		item->setData(Qt::UserRole, deputy.subject);
	}
	if (d->successorsList->currentRow() < 0 && d->successorsList->count() > 0) {
		d->successorsList->setCurrentRow(0);
	}
}

void CollabServiceWidget::onPortModeChanged() {
	const QString mode = d->portModeCombo->currentData().toString();
	d->portSpin->setEnabled(mode == QStringLiteral("fixed"));
}

void CollabServiceWidget::refresh() {
	if (!d->host) {
		return;
	}
	refreshAuthoritySection();
	const auto descriptor = d->host->service(d->serviceId);
	d->updating = true;
	if (!descriptor) {
		d->nameEdit->clear();
		d->nameEdit->setEnabled(false);
		d->updating = false;
		return;
	}
	d->nameEdit->setEnabled(true);
	d->nameEdit->setText(descriptor->name);
	const int modeIndex = d->portModeCombo->findData(
		servicePortModeName(descriptor->portMode));
	d->portModeCombo->setCurrentIndex(modeIndex >= 0 ? modeIndex : 0);
	d->portSpin->setValue(static_cast<int>(descriptor->port));
	d->portSpin->setEnabled(descriptor->portMode == ServicePortMode::Fixed);
	const int visibilityIndex = d->visibilityCombo->findData(
		serviceVisibilityName(descriptor->visibility));
	d->visibilityCombo->setCurrentIndex(visibilityIndex >= 0 ? visibilityIndex : 0);
	const int trustIndex = d->trustCombo->findData(
		serviceTrustModeName(descriptor->trustMode));
	d->trustCombo->setCurrentIndex(trustIndex >= 0 ? trustIndex : 1);
	d->lobbyVisible->setChecked(descriptor->visibleInLobby);
	d->updating = false;
	refreshMembers();
}

bool CollabServiceWidget::save() {
	const auto existing = d->host ? d->host->service(d->serviceId) : std::nullopt;
	if (!existing) {
		emit statusMessage(QStringLiteral("Сервис не найден."), true);
		return false;
	}
	ServiceDescriptor updated = *existing;
	updated.name = d->nameEdit->text().trimmed();
	if (updated.name.isEmpty()) {
		emit statusMessage(QStringLiteral("Имя сервиса не может быть пустым."), true);
		return false;
	}
	if (const auto mode = servicePortModeFromName(
		d->portModeCombo->currentData().toString())) {
		updated.portMode = *mode;
	}
	updated.port = static_cast<quint16>(d->portSpin->value());
	if (updated.portMode == ServicePortMode::Fixed && updated.port == 0) {
		emit statusMessage(QStringLiteral("Для фиксированного порта нужен номер."), true);
		return false;
	}
	if (const auto visibility = serviceVisibilityFromName(
		d->visibilityCombo->currentData().toString())) {
		updated.visibility = *visibility;
	}
	if (const auto trust = serviceTrustModeFromName(
		d->trustCombo->currentData().toString())) {
		updated.trustMode = *trust;
	}
	updated.visibleInLobby = d->lobbyVisible->isChecked();
	QString error;
	if (!d->host->updateService(updated, &error)) {
		emit statusMessage(QStringLiteral("Сервис не сохранён: %1").arg(error), true);
		return false;
	}
	emit statusMessage(QStringLiteral("Сервис сохранён."), false);
	refresh();
	return true;
}

void CollabServiceWidget::refreshMembers() {
	if (!d->host || !d->members) {
		return;
	}
	const QString previous = d->rightsSubject;
	d->members->clear();
	auto roles = d->host->serviceRoles(d->serviceId);
	QStringList subjects = roles.keys();
	std::sort(subjects.begin(), subjects.end());
	if (!subjects.contains(QStringLiteral("all"))) {
		auto* item = new QListWidgetItem(QStringLiteral("all  ·  все"),
			d->members);
		item->setData(Qt::UserRole, QStringLiteral("all"));
		if (previous == QStringLiteral("all")) {
			d->members->setCurrentItem(item);
		}
	}
	for (const auto& subject : subjects) {
		const QString name = d->host->names()
			? d->host->names()->displayName(subject, subject) : subject;
		auto* item = new QListWidgetItem(QStringLiteral("%1  ·  %2")
			.arg(name, serviceRoleName(roles.value(subject))), d->members);
		item->setData(Qt::UserRole, subject);
		if (subject == previous) {
			d->members->setCurrentItem(item);
		}
	}
	if (d->members->currentRow() < 0 && d->members->count() > 0) {
		d->members->setCurrentRow(0);
	}
	loadRights();
}

void CollabServiceWidget::loadRights() {
	const auto* item = d->members ? d->members->currentItem() : nullptr;
	d->updating = true;
	d->rights->clearProperties();
	d->declarations.clear();
	d->values.clear();
	if (!item || !d->host) {
		d->rightsDescription->clear();
		d->updating = false;
		return;
	}
	d->rightsSubject = item->data(Qt::UserRole).toString();
	const auto descriptor = d->host->service(d->serviceId);
	const QString documentId = descriptor ? descriptor->document.id : QString();
	const auto effective = d->host->effectiveRightsForSubject(d->serviceId,
		d->rightsSubject, documentId);
	d->declarations = d->host->accessDeclarations(d->serviceId);
	QList<PropertyData> properties;
	for (const auto& declaration : d->declarations) {
		PropertyData property;
		property.id = declaration.key;
		property.label = declaration.title.isEmpty()
			? declaration.key : declaration.title;
		property.tooltip = declaration.key;
		const QVariant current = effective
			? effective->value(declaration.key, declaration.defaultValue)
			: declaration.defaultValue;
		d->values.insert(declaration.key, current);
		switch (declaration.type) {
		case RightType::Bool:
			property.type = PropertyType::Boolean;
			property.value = current.toBool();
			break;
		case RightType::Integer:
			property.type = PropertyType::Number;
			property.value = current.toInt();
			property.minVal = 0;
			property.maxVal = 100000;
			break;
		case RightType::Set:
			property.type = PropertyType::Text;
			property.value = current.toStringList().join(QStringLiteral(", "));
			break;
		}
		properties.append(property);
	}
	d->rights->setProperties(properties);
	d->rightsDescription->setText(QStringLiteral(
		"Выберите право, чтобы увидеть описание. Область задаётся автоматически "
		"по типу права."));
	d->updating = false;
}

void CollabServiceWidget::updateDescription(const QString& key) {
	const auto declaration = std::find_if(d->declarations.cbegin(),
		d->declarations.cend(),
		[&key](const RightDeclaration& entry) { return entry.key == key; });
	if (declaration == d->declarations.cend()) {
		return;
	}
	d->rightsDescription->setText(QStringLiteral("%1\n%2\nОбласть: %3")
		.arg(declaration->title, declaration->key,
			declaration->itemScoped
				? QStringLiteral("документ/объект")
				: QStringLiteral("сервис")));
}

void CollabServiceWidget::applyRights() {
	const bool pending = d->hasPendingRights;
	const QString subject = pending ? d->pendingSubject : d->rightsSubject;
	if (!d->host || subject.isEmpty()) {
		d->hasPendingRights = false;
		return;
	}
	const auto descriptor = d->host->service(d->serviceId);
	const QString documentId = descriptor ? descriptor->document.id : QString();
	// setAccessRule() ниже испускает servicesChanged и перезагружает список
	// прав; работаем с копиями, иначе range-for идёт по очищенному вектору.
	const QVector<RightDeclaration> declarations = pending
		? d->pendingDeclarations : d->declarations;
	const QHash<QString, QVariant> values = pending
		? d->pendingValues : d->values;
	QString error;
	for (const auto& declaration : declarations) {
		const QVariant value = values.value(declaration.key,
			declaration.defaultValue);
		AccessRule rule;
		rule.subject = subject;
		rule.scope = declaration.itemScoped && !documentId.isEmpty()
			? QStringLiteral("doc:%1").arg(documentId)
			: QStringLiteral("service");
		rule.key = declaration.key;
		if (declaration.type == RightType::Bool) {
			rule.value = value.toBool()
				? QStringLiteral("allow") : QStringLiteral("deny");
		}
		else if (declaration.type == RightType::Integer) {
			rule.value = value.toInt();
		}
		else {
			QStringList entries;
			QString text = value.toString();
			if (text.isEmpty()) {
				text = value.toStringList().join(QStringLiteral(", "));
			}
			for (const auto& entry : text.split(
				QLatin1Char(','), Qt::SkipEmptyParts)) {
				entries.append(entry.trimmed());
			}
			rule.value = QJsonArray::fromStringList(entries);
		}
		if (!d->host->setAccessRule(d->serviceId, rule, &error)) {
			d->hasPendingRights = false;
			emit statusMessage(QStringLiteral("Права не сохранены: %1").arg(error), true);
			return;
		}
	}
	d->hasPendingRights = false;
	emit statusMessage(QStringLiteral("Права сохранены."), false);
	loadRights();
}

void CollabServiceWidget::cancelRights() {
	refresh();
	loadRights();
}
