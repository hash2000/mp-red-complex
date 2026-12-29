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
	layout->addLayout(buttons);

	connect(settingsSave, &QPushButton::clicked, this, [this] { save(); });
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
