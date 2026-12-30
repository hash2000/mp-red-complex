#include "Content/CollabModule/widgets/collab_network_widget.h"
#include "Libs/CollabNet/collab_network_service.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/widgets/guest_chat_dialog.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/system_options/system_option.h"

#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGuiApplication>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSet>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStandardItemModel>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace {
QString disconnectReasonName(DisconnectReason reason) {
	switch (reason) {
	case DisconnectReason::LocalRequest:
		return QStringLiteral("локальный запрос");
	case DisconnectReason::RemoteRequest:
		return QStringLiteral("удалённый запрос");
	case DisconnectReason::Timeout:
		return QStringLiteral("таймаут");
	case DisconnectReason::HandshakeFailed:
		return QStringLiteral("ошибка рукопожатия");
	case DisconnectReason::TransportError:
		return QStringLiteral("ошибка транспорта");
	case DisconnectReason::ProtocolError:
		return QStringLiteral("ошибка протокола");
	}
	return QStringLiteral("неизвестно");
}
} // namespace

class CollabNetworkWidget::Private {
public:
	CollabNetworkWidget* q = nullptr;
	CollabNetworkService* service = nullptr;
	CollabHostService* host = nullptr;
	QCheckBox* enabledCheck = nullptr;
	QCheckBox* discoveryCheck = nullptr;
	QComboBox* transportCombo = nullptr;
	QLabel* tcpModeInfoLabel = nullptr;
	QLineEdit* addressEdit = nullptr;
	QPushButton* connectAddressButton = nullptr;
	QComboBox* natModeCombo = nullptr;
	QLabel* natStatusValue = nullptr;
	QPushButton* natCopyButton = nullptr;
	QPushButton* natRefreshButton = nullptr;
	QPushButton* manualExternalApplyButton = nullptr;
	QPushButton* manualCodeButton = nullptr;
	QLineEdit* manualExternalEdit = nullptr;
	QLabel* statusValue = nullptr;
	QLabel* peerIdValue = nullptr;
	QLabel* portValue = nullptr;
	QListWidget* peersList = nullptr;
	QTimer* refreshTimer = nullptr;
	QPushButton* lobbyButton = nullptr;
	QPushButton* chatButton = nullptr;
	QPlainTextEdit* log = nullptr;
	QString selectedPeer;
	struct RowState {
		PeerInfo peer;
		bool requested = false;
		bool connected = false;
		bool connecting = false;
		bool lobby = false;
		QString status;
	};
	QHash<QString, RowState> rows;
	QHash<PeerId, QPointer<GuestChatDialog>> guestChatDialogs;
	QString lastSignature;
	bool updating = false;
};

CollabNetworkWidget::CollabNetworkWidget(CollabNetworkService* service,
	CollabHostService* host, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	d->service = service;
	d->host = host;

	auto* tabs = new QTabWidget(this);

	auto* networkTab = new QWidget(tabs);
	auto* networkLayout = new QVBoxLayout(networkTab);
	d->enabledCheck = new QCheckBox(QStringLiteral("Сетевой режим"), networkTab);
	auto* networkHeader = new QHBoxLayout();
	networkHeader->addWidget(d->enabledCheck);
	d->discoveryCheck = new QCheckBox(
		QStringLiteral("Автообнаружение (LAN)"), networkTab);
	d->discoveryCheck->setObjectName(
		QStringLiteral("CollabNetworkDiscoveryCheck"));
	d->discoveryCheck->setToolTip(QStringLiteral(
		"Автоматически искать узлы в локальной сети и объявлять себя маяком. "
		"По умолчанию выключено и не зависит от сетевого режима; "
		"подключение по адресу работает всегда."));
	networkHeader->addWidget(d->discoveryCheck);
	networkHeader->addStretch(1);
	auto* servicesButton = new QPushButton(
		QStringLiteral("🧩  Сервисы"), networkTab);
	servicesButton->setToolTip(QStringLiteral("Перейти к сервисам"));
	servicesButton->setAccessibleName(QStringLiteral("Сервисы"));
	auto* lobbyButton = new QPushButton(QStringLiteral("🏠  Лобби"), networkTab);
	lobbyButton->setToolTip(QStringLiteral("Открыть лобби"));
	lobbyButton->setAccessibleName(QStringLiteral("Лобби"));
	auto* guestButton = new QPushButton(
		QStringLiteral("👥  Гостевая комната"), networkTab);
	guestButton->setToolTip(QStringLiteral("Гостевая комната"));
	guestButton->setAccessibleName(QStringLiteral("Гостевая комната"));
	auto* auditButton = new QPushButton(QStringLiteral("🧾  Аудит"), networkTab);
	auditButton->setToolTip(QStringLiteral("Аудит сервера"));
	auditButton->setAccessibleName(QStringLiteral("Аудит"));
	auto* invitesButton = new QPushButton(QStringLiteral("✉  Приглашения"), networkTab);
	invitesButton->setToolTip(QStringLiteral("Выданные приглашения и их статусы"));
	invitesButton->setAccessibleName(QStringLiteral("Приглашения"));
	networkLayout->addLayout(networkHeader);

	auto* form = new QFormLayout();
	d->statusValue = new QLabel(networkTab);
	d->peerIdValue = new QLabel(networkTab);
	d->portValue = new QLabel(networkTab);
	d->peerIdValue->setTextInteractionFlags(Qt::TextSelectableByMouse);
	form->addRow(QStringLiteral("Состояние"), d->statusValue);
	form->addRow(QStringLiteral("peerId"), d->peerIdValue);
	form->addRow(QStringLiteral("Порт"), d->portValue);

	d->transportCombo = new QComboBox(networkTab);
	d->transportCombo->setObjectName(QStringLiteral("CollabNetworkTransport"));
	d->transportCombo->addItem(QStringLiteral("GNS (P2P/ICE, по умолчанию)"),
		QStringLiteral("gns"));
	d->transportCombo->addItem(QStringLiteral("TCP/TLS комната (только подключение)"),
		QStringLiteral("tcp"));
	if (!CollabNetworkService::isGnsCompiledIn()) {
		if (auto* itemModel = qobject_cast<QStandardItemModel*>(d->transportCombo->model())) {
			if (auto* item = itemModel->item(0)) {
				item->setEnabled(false);
				item->setToolTip(QStringLiteral("Сборка без GNS"));
			}
		}
		d->transportCombo->setToolTip(QStringLiteral(
			"Сборка без GNS: доступен только транспорт TCP/TLS комнаты."));
	}
	form->addRow(QStringLiteral("Транспорт"), d->transportCombo);

	auto* addressRow = new QHBoxLayout();
	d->addressEdit = new QLineEdit(networkTab);
	d->addressEdit->setObjectName(QStringLiteral("CollabNetworkAddressEdit"));
	d->addressEdit->setPlaceholderText(QStringLiteral("host:port сервера комнаты (tcp://… или tls://…)"));
	d->connectAddressButton = new QPushButton(QStringLiteral("Подключить"), networkTab);
	d->connectAddressButton->setObjectName(QStringLiteral("CollabNetworkConnectAddress"));
	addressRow->addWidget(d->addressEdit, 1);
	addressRow->addWidget(d->connectAddressButton);
	form->addRow(QStringLiteral("Адрес комнаты"), addressRow);
	networkLayout->addLayout(form);
	auto* actionColumn = new QVBoxLayout();
	for (auto* button : { servicesButton, lobbyButton, guestButton, auditButton, invitesButton }) {
		button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
		actionColumn->addWidget(button);
	}
	networkLayout->addLayout(actionColumn);

	auto* natGroup = new QGroupBox(QStringLiteral("Доступ из интернета (NAT / ICE)"), networkTab);
	natGroup->setObjectName(QStringLiteral("CollabNetworkNatGroup"));
	auto* natLayout = new QVBoxLayout(natGroup);
	auto* natModeRow = new QHBoxLayout();
	natModeRow->addWidget(new QLabel(QStringLiteral("Режим:"), natGroup));
	d->natModeCombo = new QComboBox(natGroup);
	d->natModeCombo->setObjectName(QStringLiteral("CollabNetworkNatMode"));
	d->natModeCombo->addItem(QStringLiteral("Выключено"),
		QStringLiteral("off"));
	d->natModeCombo->addItem(QStringLiteral("UPnP / NAT-PMP + ICE custom signaling"),
		QStringLiteral("auto"));
	d->natModeCombo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	natModeRow->addWidget(d->natModeCombo, 1);
	natLayout->addLayout(natModeRow);
	auto* manualExternalRow = new QHBoxLayout();
	manualExternalRow->addWidget(new QLabel(QStringLiteral("Вручную:"), natGroup));
	d->manualExternalEdit = new QLineEdit(natGroup);
	d->manualExternalEdit->setObjectName(QStringLiteral("CollabManualExternalAddress"));
	d->manualExternalEdit->setPlaceholderText(QStringLiteral("Свой внешний host:port (если известен)"));
	d->manualExternalEdit->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	auto* manualExternalApply = d->manualExternalApplyButton = new QPushButton(QStringLiteral("Задать"), natGroup);
	manualExternalApply->setObjectName(QStringLiteral("CollabManualExternalApply"));
	manualExternalApply->setFixedWidth(64);
	manualExternalRow->addWidget(d->manualExternalEdit, 1);
	manualExternalRow->addWidget(manualExternalApply);
	natLayout->addLayout(manualExternalRow);
	d->natStatusValue = new QLabel(natGroup);
	d->natStatusValue->setObjectName(QStringLiteral("CollabNetworkNatStatus"));
	d->natStatusValue->setWordWrap(true);
	d->natStatusValue->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	natLayout->addWidget(d->natStatusValue);
	auto* natButtons = new QHBoxLayout();
	auto* natRefresh = d->natRefreshButton = new QPushButton(QStringLiteral("↻"), natGroup);
	natRefresh->setObjectName(QStringLiteral("CollabNetworkNatRefresh"));
	natRefresh->setToolTip(QStringLiteral("Обновить маппинг NAT (UPnP / NAT-PMP) и повторить STUN-запрос"));
	natRefresh->setFixedWidth(32);
	d->natCopyButton = new QPushButton(QStringLiteral("⧉"), natGroup);
	d->natCopyButton->setObjectName(QStringLiteral("CollabNetworkNatCopyEndpoint"));
	d->natCopyButton->setToolTip(QStringLiteral("Скопировать внешний адрес host:port"));
	d->natCopyButton->setFixedWidth(32);
	auto* manualCodeButton = d->manualCodeButton = new QPushButton(QStringLiteral("ICE-код"), natGroup);
	manualCodeButton->setObjectName(QStringLiteral("CollabNetworkManualCode"));
	manualCodeButton->setToolTip(QStringLiteral(
		"Ручной обмен кодами сигналинга RCSI1 без общего сервера"));
	natButtons->addWidget(natRefresh);
	natButtons->addWidget(d->natCopyButton);
	natButtons->addWidget(manualCodeButton);
	natButtons->addStretch(1);
	natLayout->addLayout(natButtons);
	networkLayout->addWidget(natGroup);
	d->tcpModeInfoLabel = new QLabel(QStringLiteral(
		"TCP-режим комнаты: используйте адрес сервера host:port. Настройки GNS P2P/ICE, "
		"ручного сигналинга и NAT-маппинга в этом режиме не применяются."), networkTab);
	d->tcpModeInfoLabel->setObjectName(QStringLiteral("CollabNetworkTcpModeInfo"));
	d->tcpModeInfoLabel->setWordWrap(true);
	d->tcpModeInfoLabel->setVisible(false);
	networkLayout->addWidget(d->tcpModeInfoLabel);
	auto* devToolsButton = new QToolButton(networkTab);
	devToolsButton->setObjectName(QStringLiteral("CollabNetworkDevTools"));
	devToolsButton->setText(QStringLiteral("🧪  DevTools"));
	devToolsButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	devToolsButton->setToolTip(QStringLiteral("Открыть отладку сетевых событий Collab"));
	devToolsButton->setAccessibleName(QStringLiteral("DevTools"));
	networkLayout->addWidget(devToolsButton, 0, Qt::AlignLeft);
	networkLayout->addStretch(1);
	tabs->addTab(networkTab, QStringLiteral("Сеть"));

	auto* peersTab = new QWidget(tabs);
	auto* peersLayout = new QVBoxLayout(peersTab);
	d->peersList = new QListWidget(peersTab);
	d->log = new QPlainTextEdit(peersTab);
	d->log->setReadOnly(true);
	d->log->setPlaceholderText(QStringLiteral("Журнал подключений"));
	auto* peersSplitter = new QSplitter(Qt::Vertical, peersTab);
	peersSplitter->addWidget(d->peersList);
	peersSplitter->addWidget(d->log);
	peersSplitter->setStretchFactor(0, 3);
	peersSplitter->setStretchFactor(1, 1);
	peersLayout->addWidget(peersSplitter, 1);
	auto* refreshButton = new QPushButton(QStringLiteral("↻"), peersTab);
	refreshButton->setToolTip(QStringLiteral("Обновить список соседей"));
	refreshButton->setAccessibleName(QStringLiteral("Обновить"));
	d->lobbyButton = new QPushButton(QStringLiteral("🏠"), peersTab);
	d->lobbyButton->setToolTip(QStringLiteral("Открыть лобби узла"));
	d->lobbyButton->setAccessibleName(QStringLiteral("В лобби"));
	d->lobbyButton->setVisible(false);
	d->chatButton = new QPushButton(QStringLiteral("💬"), peersTab);
	d->chatButton->setToolTip(QStringLiteral("Чат с гостем до входа в лобби"));
	d->chatButton->setAccessibleName(QStringLiteral("Чат с гостем"));
	d->chatButton->setVisible(false);
	auto* clearLogButton = new QPushButton(QStringLiteral("🧹"), peersTab);
	clearLogButton->setToolTip(QStringLiteral("Очистить журнал подключений"));
	clearLogButton->setAccessibleName(QStringLiteral("Очистить журнал"));
	auto* helpButton = new QPushButton(QStringLiteral("❔"), peersTab);
	helpButton->setToolTip(QStringLiteral("Справка по причинам отключения"));
	helpButton->setAccessibleName(QStringLiteral("Справка"));
	auto* peerActions = new QHBoxLayout();
	peerActions->addWidget(d->lobbyButton);
	peerActions->addWidget(d->chatButton);
	peerActions->addStretch(1);
	peerActions->addWidget(helpButton);
	peerActions->addWidget(clearLogButton);
	peerActions->addWidget(refreshButton);
	peersLayout->addLayout(peerActions);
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
	connect(d->natModeCombo, &QComboBox::currentIndexChanged, this,
		[this](int index) {
			if (d->updating || !d->service || index < 0) {
				return;
			}
			const QString mode = d->natModeCombo->itemData(index).toString();
			QString error;
			if (!d->service->setNatMode(mode, &error)) {
				emit statusMessage(QStringLiteral("NAT-режим не изменён: %1").arg(error), true);
			}
			refresh();
		});
	connect(natRefresh, &QPushButton::clicked, this, [this] {
		if (d->service) {
			d->service->refreshNatMapping();
		}
	});
	connect(d->natCopyButton, &QPushButton::clicked, this, [this] {
		if (!d->service) {
			return;
		}
		const QString endpoint = d->service->externalEndpointText();
		if (endpoint.isEmpty()) {
			emit statusMessage(QStringLiteral("Внешний адрес маппинга ещё не получен."), true);
			return;
		}
		QGuiApplication::clipboard()->setText(endpoint);
		emit statusMessage(QStringLiteral("Внешний адрес скопирован: %1").arg(endpoint), false);
	});
	auto applyManualExternal = [this] {
		if (!d->service) {
			return;
		}
		QString error;
		const QString value = d->manualExternalEdit->text().trimmed();
		if (!d->service->setManualExternalAddress(value, &error)) {
			emit statusMessage(QStringLiteral("Внешний адрес не сохранён: %1").arg(error), true);
			return;
		}
		emit statusMessage(value.isEmpty()
			? QStringLiteral("Ручной внешний адрес сброшен.")
			: QStringLiteral("Внешний адрес задан вручную: %1").arg(d->service->manualExternalAddress()), false);
		refresh();
	};
	connect(manualExternalApply, &QPushButton::clicked, this, applyManualExternal);
	connect(d->manualExternalEdit, &QLineEdit::returnPressed, this, applyManualExternal);

	connect(manualCodeButton, &QPushButton::clicked, this, [this] {
		if (!d->service) {
			return;
		}
		const bool previousManual = d->service->isManualSignalingEnabled();
		d->service->setManualSignalingEnabled(true);
		QDialog dialog(this);
		dialog.setObjectName(QStringLiteral("CollabManualSignalDialog"));
		dialog.setWindowTitle(QStringLiteral("Ручной обмен P2P-кодами (ICE custom signaling)"));
		dialog.resize(640, 600);
		auto* layout = new QVBoxLayout(&dialog);
		auto* hint = new QLabel(QStringLiteral(
			"<b>Если уже есть общий подключённый пир</b> (общий друг/комната в «Сети»): "
			"коды вручную не нужны — подключайтесь командой "
			"<code>collab-network action=connect, address=p2p:PEER_ID</code>, сигналы пойдут через общего пира.<br><br>"
			"<b>Ручной обмен без общего пира (через мессенджер):</b><br>"
			"0. На обеих машинах включите «Сетевой режим». Если вы за двумя разными NAT в интернете, "
			"для ICE нужны публичные кандидаты: укажите <code>collab.stunServers</code> "
			"(например <code>stun:stun.l.google.com:19302</code>) или внешний маппинг.<br>"
			"1. Передайте друг другу свои <b>peerId</b> (строка выше).<br>"
			"2. Инициатор вставляет <b>peerId собеседника</b> в нижнее поле и нажимает «Начать к peerId» — "
			"через 1–3 с в поле «Мой код» появится код.<br>"
			"3. Нажмите «Скопировать мой код» и отправьте код собеседнику любым мессенджером.<br>"
			"4. Собеседник вставляет код в поле «Код собеседника» и нажимает «Принять код». "
			"Его ответный код появится в его поле «Мой код» автоматически — он должен отправить его обратно вам.<br>"
			"5. Вставьте ответный код к себе и нажмите «Принять код». После обмена кодами "
			"ICE-соединение устанавливается автоматически."), &dialog);
		hint->setWordWrap(true);
		hint->setTextFormat(Qt::RichText);
		layout->addWidget(hint);

		auto* myPeerRow = new QHBoxLayout();
		myPeerRow->addWidget(new QLabel(QStringLiteral("Мой peerId:"), &dialog));
		auto* myPeerValue = new QLineEdit(QString::fromLatin1(d->service->localPeerId()), &dialog);
		myPeerValue->setReadOnly(true);
		myPeerValue->setObjectName(QStringLiteral("CollabManualMyPeerId"));
		myPeerRow->addWidget(myPeerValue, 1);
		auto* copyPeerId = new QPushButton(QStringLiteral("Копировать peerId"), &dialog);
		myPeerRow->addWidget(copyPeerId);
		layout->addLayout(myPeerRow);

		auto* myCodeLabel = new QLabel(QStringLiteral("Мой код (для отправки собеседнику):"), &dialog);
		layout->addWidget(myCodeLabel);
		auto* myCode = new QPlainTextEdit(&dialog);
		myCode->setObjectName(QStringLiteral("CollabManualMyCode"));
		myCode->setReadOnly(true);
		myCode->setPlaceholderText(QStringLiteral(
			"Пока пусто — код появится после «Начать к peerId» или после «Принять код»."));
		myCode->setPlainText(d->service->takeManualSignalCode());
		layout->addWidget(myCode);
		auto* codeButtons = new QHBoxLayout();
		auto* refreshCode = new QPushButton(QStringLiteral("Обновить мой код"), &dialog);
		auto* copyCode = new QPushButton(QStringLiteral("Скопировать мой код"), &dialog);
		codeButtons->addWidget(refreshCode);
		codeButtons->addWidget(copyCode);
		codeButtons->addStretch(1);
		layout->addLayout(codeButtons);

		auto* peerCodeLabel = new QLabel(QStringLiteral("Код собеседника (вставьте сюда):"), &dialog);
		layout->addWidget(peerCodeLabel);
		auto* peerCode = new QPlainTextEdit(&dialog);
		peerCode->setObjectName(QStringLiteral("CollabManualPeerCode"));
		peerCode->setPlaceholderText(QStringLiteral("Вставьте сюда JSON-код или строку RCSI1 от собеседника"));
		layout->addWidget(peerCode);
		auto* acceptCode = new QPushButton(QStringLiteral("Принять код"), &dialog);
		acceptCode->setObjectName(QStringLiteral("CollabManualAcceptCode"));
		layout->addWidget(acceptCode, 0, Qt::AlignLeft);

		auto* peerIdRow = new QHBoxLayout();
		auto* peerIdEdit = new QLineEdit(&dialog);
		peerIdEdit->setObjectName(QStringLiteral("CollabManualTargetPeerId"));
		peerIdEdit->setPlaceholderText(QStringLiteral("peerId собеседника (32 hex) — для старта первым шагом"));
		auto* startPeer = new QPushButton(QStringLiteral("Начать к peerId"), &dialog);
		startPeer->setObjectName(QStringLiteral("CollabManualStartPeer"));
		peerIdRow->addWidget(peerIdEdit, 1);
		peerIdRow->addWidget(startPeer);
		layout->addLayout(peerIdRow);

		auto* dialogStatus = new QLabel(&dialog);
		dialogStatus->setObjectName(QStringLiteral("CollabManualDialogStatus"));
		dialogStatus->setWordWrap(true);
		dialogStatus->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		dialogStatus->setText(QStringLiteral("Сетевой режим на этом узле: %1. Выберите действие выше.")
			.arg(d->service->isRunning() ? QStringLiteral("включён") : QStringLiteral("выключен (поднимется автоматически при старте подключения)")));
		layout->addWidget(dialogStatus);

		auto* closeBox = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
		connect(closeBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
		layout->addWidget(closeBox);

		auto refreshMyCode = [this, myCode] {
			const QString current = d->service->takeManualSignalCode();
			if (!current.isEmpty() && myCode->toPlainText() != current) {
				myCode->setPlainText(current);
			}
		};
		auto scheduleRefresh = [&dialog, refreshMyCode] {
			QTimer::singleShot(300, &dialog, refreshMyCode);
			QTimer::singleShot(1000, &dialog, refreshMyCode);
			QTimer::singleShot(2000, &dialog, refreshMyCode);
		};

		connect(copyPeerId, &QPushButton::clicked, &dialog, [this, dialogStatus] {
			QGuiApplication::clipboard()->setText(QString::fromLatin1(d->service->localPeerId()));
			dialogStatus->setText(QStringLiteral("Ваш peerId скопирован в буфер обмена."));
		});
		connect(refreshCode, &QPushButton::clicked, &dialog, [this, myCode, dialogStatus] {
			const QString current = d->service->takeManualSignalCode();
			if (current.isEmpty()) {
				dialogStatus->setText(QStringLiteral(
					"Исходящих сигнальных пакетов пока нет. Вставьте peerId собеседника ниже и нажмите "
					"«Начать к peerId», либо вставьте и примите его код выше."));
			}
			else {
				myCode->setPlainText(current);
				dialogStatus->setText(QStringLiteral("Мой код обновлён — можно нажимать «Скопировать мой код»."));
			}
		});
		connect(copyCode, &QPushButton::clicked, &dialog, [this, myCode, refreshMyCode, dialogStatus] {
			refreshMyCode();
			const QString text = myCode->toPlainText();
			if (text.isEmpty()) {
				dialogStatus->setText(QStringLiteral(
					"Мой код пока пуст — скопировать нечего. Сначала нажмите «Начать к peerId» "
					"или примите код собеседника."));
				return;
			}
			QGuiApplication::clipboard()->setText(text);
			dialogStatus->setText(QStringLiteral("Мой код скопирован. Передайте его собеседнику и попросите его код."));
		});
		connect(acceptCode, &QPushButton::clicked, &dialog,
			[this, peerCode, dialogStatus, scheduleRefresh] {
				QString error;
				if (d->service->acceptManualSignalCode(peerCode->toPlainText(), &error)) {
					dialogStatus->setText(QStringLiteral(
						"Код собеседника принят GNS. Ответные сигнальные пакеты формируются — "
						"через 1–2 с ваш ответный код появится в поле «Мой код» выше (обновите и отправьте его собеседнику)."));
					scheduleRefresh();
				}
				else {
					dialogStatus->setText(QStringLiteral("Код не принят: %1").arg(
						error.isEmpty() ? QStringLiteral("неизвестная ошибка") : error));
				}
			});
		connect(startPeer, &QPushButton::clicked, &dialog,
			[this, peerIdEdit, dialogStatus, scheduleRefresh] {
				QString error;
				if (!d->service->connectP2P(peerIdEdit->text().trimmed(), &error)) {
					dialogStatus->setText(QStringLiteral("Не удалось начать подключение: %1")
						.arg(error.isEmpty() ? QStringLiteral("проверьте peerId") : error));
					return;
				}
				dialogStatus->setText(QStringLiteral(
					"Подключение к пиру инициировано. GNS собирает ICE-кандидаты — через 1–2 с "
					"нажмите «Скопировать мой код» (поле выше тоже обновится автоматически)."));
				scheduleRefresh();
			});
		auto* codeTimer = new QTimer(&dialog);
		codeTimer->setInterval(500);
		connect(codeTimer, &QTimer::timeout, &dialog, [myCode, refreshMyCode] {
			if (!myCode->hasFocus()) {
				refreshMyCode();
			}
		});
		codeTimer->start();
		dialog.exec();
		d->service->setManualSignalingEnabled(previousManual);
	});
	connect(d->transportCombo, &QComboBox::currentIndexChanged, this,
		[this](int index) {
			if (d->updating || !d->service || index < 0 || !d->service->globalContext()) {
				return;
			}
			const QString kind = d->transportCombo->itemData(index).toString();
			if (!CollabNetworkService::isGnsCompiledIn()
				&& kind == QLatin1String("gns")) {
				refresh();
				return;
			}
			d->service->globalContext()->setVariable(
				QString::fromLatin1(SystemOptions::kCollabTransport), kind);
			emit statusMessage(kind == QLatin1String("tcp")
				? QStringLiteral("Выбран транспорт TCP/TLS комнаты — укажите адрес host:port для подключения.")
				: QStringLiteral("Выбран транспорт GNS (P2P/ICE)."), false);
			refresh();
		});
	auto connectAddress = [this] {
		if (!d->service || !d->addressEdit) {
			return;
		}
		QString error;
		const QString address = d->addressEdit->text().trimmed();
		if (address.isEmpty() || !d->service->connectTo(address, QString(), &error)) {
			emit statusMessage(error.isEmpty()
				? QStringLiteral("Укажите адрес сервера комнаты в формате host:port.") : error, true);
			return;
		}
		emit statusMessage(QStringLiteral("Подключение к %1 запущено.").arg(address), false);
		refresh();
	};
	connect(d->connectAddressButton, &QPushButton::clicked, this, connectAddress);
	connect(d->addressEdit, &QLineEdit::returnPressed, this, connectAddress);
	connect(d->discoveryCheck, &QCheckBox::toggled, this, [this](bool checked) {
		if (d->updating || !d->service) {
			return;
		}
		QString error;
		if (!d->service->setDiscoveryEnabled(checked, &error)) {
			emit statusMessage(QStringLiteral("Автообнаружение не изменено: %1").arg(error),
				true);
			refresh();
			return;
		}
		emit statusMessage(checked
			? QStringLiteral("Автообнаружение включено.")
			: QStringLiteral("Автообнаружение выключено."), false);
	});
	connect(refreshButton, &QPushButton::clicked, this,
		&CollabNetworkWidget::refresh);
	connect(devToolsButton, &QToolButton::clicked, this,
		&CollabNetworkWidget::openDevToolsRequested);
	connect(d->lobbyButton, &QPushButton::clicked, this,
		&CollabNetworkWidget::openLobbyRequested);
	connect(d->chatButton, &QPushButton::clicked, this, [this] {
		const auto it = d->rows.constFind(d->selectedPeer);
		if (it == d->rows.constEnd() || !d->host) {
			return;
		}
		auto* dialog = new GuestChatDialog(d->host,
			QByteArray::fromHex(d->selectedPeer.toLatin1()),
			QStringLiteral("Чат с %1").arg(it->peer.displayName), this);
		dialog->setAttribute(Qt::WA_DeleteOnClose);
		dialog->show();
	});
	if (d->host) {
		connect(d->host, &CollabHostService::guestChatMessageReceived, this,
			[this](const PeerId& peer, const QString& author,
				const QString& text, qint64) {
				// На сервере чатом занимается гостевая комната. Клиенту
				// открываем диалог, иначе сообщение до входа в лобби
				// просто некуда показать.
				if (d->host->hasLocalServices()) {
					return;
				}
				auto& dialog = d->guestChatDialogs[peer];
				if (!dialog) {
					QString name;
					const auto it = d->rows.constFind(QString::fromLatin1(peer.toHex()));
					if (it != d->rows.constEnd()) {
						name = it->peer.displayName;
					}
					dialog = new GuestChatDialog(d->host, peer,
						name.isEmpty() ? QStringLiteral("Чат с сервером")
							: QStringLiteral("Чат с %1").arg(name), this);
					dialog->setAttribute(Qt::WA_DeleteOnClose);
					dialog->show();
				}
				dialog->addIncoming(author, text);
			});
	}
	connect(clearLogButton, &QPushButton::clicked, d->log,
		&QPlainTextEdit::clear);
	connect(helpButton, &QPushButton::clicked, this, [this] {
		QMessageBox::information(this, QStringLiteral("Причины отключения"),
			QStringLiteral(
				"<b>1 — RemoteRequest</b><br>"
				"Удалённая сторона закрыла соединение (Bye): выключила сеть, "
				"выгнала участника или завершила приложение.<br><br>"
				"<b>2 — Timeout</b><br>"
				"Не пришли ping/pong за отведённое время.<br><br>"
				"<b>3 — HandshakeFailed</b><br>"
				"Не сошлись версия протокола, appId, подпись карточки или "
				"параметр комнаты.<br><br>"
				"<b>4 — TransportError</b><br>"
				"Ошибка GNS/сети: адрес недоступен, соединение разорвано "
				"транспортом.<br><br>"
				"<b>5 — ProtocolError</b><br>"
				"Нарушен протокол или закрыта лишняя встречная сессия "
				"(glare).<br><br>"
				"<b>0 — LocalRequest</b><br>"
				"Локальный узел сам закрыл соединение."));
	});
	connect(d->peersList, &QListWidget::itemDoubleClicked, this,
		[this](QListWidgetItem*) { connectSelectedPeer(); });
	connect(d->peersList, &QListWidget::currentItemChanged, this,
		[this](QListWidgetItem* current, QListWidgetItem*) {
			d->selectedPeer = current ? current->data(Qt::UserRole).toString()
				: QString();
			updateLobbyButton();
		});
	connect(servicesButton, &QPushButton::clicked, this,
		&CollabNetworkWidget::openServicesRequested);
	connect(lobbyButton, &QPushButton::clicked, this,
		&CollabNetworkWidget::openLobbyRequested);
	connect(guestButton, &QPushButton::clicked, this,
		&CollabNetworkWidget::openGuestRoomRequested);
	connect(auditButton, &QPushButton::clicked, this,
		&CollabNetworkWidget::openAuditRequested);
	connect(invitesButton, &QPushButton::clicked, this,
		&CollabNetworkWidget::openInvitesRequested);

	if (d->service) {
		connect(d->service, &CollabNetworkService::statusChanged, this,
			&CollabNetworkWidget::refresh);
		connect(d->service, &CollabNetworkService::peersChanged, this,
			&CollabNetworkWidget::refresh);
		connect(d->service, &CollabNetworkService::natStatusChanged, this,
			&CollabNetworkWidget::refresh);
		connect(d->service, &CollabNetworkService::peerDisconnected, this,
			[this](const PeerId& peer, DisconnectReason reason) {
				auto it = d->rows.find(QString::fromLatin1(peer));
				if (it != d->rows.end()) {
					it->connected = false;
					it->connecting = false;
					it->requested = true;
					it->status = QStringLiteral("отключен");
					emit statusMessage(QStringLiteral(
						"Соединение с %1 прервано: %2")
						.arg(it->peer.displayName, disconnectReasonName(reason)),
						true);
				}
				refreshPeers();
			});
		if (d->host) {
			connect(d->host, &CollabHostService::remoteCatalogChanged, this,
				[this](const PeerId&) { refreshPeers(); });
			connect(d->host, &CollabHostService::guestChanged, this,
				[this](const QString&) { refreshPeers(); });
			connect(d->host, &CollabHostService::lobbyAccessGranted, this,
				[this](const PeerId&) { refreshPeers(); });
		}
		connect(d->service, &CollabNetworkService::errorOccurred, this,
			[this](const QString& message) { emit statusMessage(message, true); });
		connect(d->service, &CollabNetworkService::connectionLog, this,
			[this](const QString& message) {
				if (!d->log) {
					return;
				}
				d->log->appendPlainText(QStringLiteral("%1  %2")
					.arg(QDateTime::currentDateTime().toString(
						QStringLiteral("HH:mm:ss")), message));
			});
		connect(d->service, &CollabNetworkService::transportError, this,
			[this](const QString& context, const QString& message) {
				if (d->log) {
					d->log->appendPlainText(QStringLiteral("%1  transport %2: %3")
						.arg(QDateTime::currentDateTime().toString(
							QStringLiteral("HH:mm:ss")), context, message));
				}
			});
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
		d->connectAddressButton->setEnabled(false);
		d->addressEdit->setEnabled(false);
		d->transportCombo->setEnabled(false);
		d->statusValue->setText(QStringLiteral("недоступно"));
		return;
	}

	const QString selectedKind = d->service->globalContext()
		? d->service->globalContext()->variable(
			QString::fromLatin1(SystemOptions::kCollabTransport),
			CollabNetworkService::defaultTransportKind()).toString().trimmed().toLower()
		: CollabNetworkService::defaultTransportKind();
	const bool tcpMode = selectedKind == QLatin1String("tcp")
		|| (!CollabNetworkService::isGnsCompiledIn()
			&& d->service->transportKind() != QLatin1String("gns")
			&& selectedKind != QLatin1String("loopback"));

	d->updating = true;
	d->enabledCheck->setChecked(d->service->isNetworkEnabled());
	d->discoveryCheck->setChecked(d->service->isDiscoveryEnabled());
	d->discoveryCheck->setEnabled(!tcpMode);
	d->discoveryCheck->setToolTip(tcpMode
		? QStringLiteral("LAN-обнаружение не применяется в TCP-режиме комнаты — подключайтесь по host:port сервера.")
		: QStringLiteral("Автоматически искать узлы в локальной сети и объявлять себя маяком. "
			"По умолчанию выключено и не зависит от сетевого режима; подключение по адресу работает всегда."));
	const int transportIndex = d->transportCombo->findData(selectedKind);
	if (transportIndex >= 0) {
		d->transportCombo->setCurrentIndex(transportIndex);
	}
	d->natModeCombo->setEnabled(!tcpMode);
	d->manualExternalEdit->setEnabled(!tcpMode);
	d->manualExternalApplyButton->setEnabled(!tcpMode);
	d->natRefreshButton->setEnabled(!tcpMode);
	d->manualCodeButton->setEnabled(!tcpMode);
	d->tcpModeInfoLabel->setVisible(tcpMode);
	d->connectAddressButton->setEnabled(true);
	d->addressEdit->setEnabled(true);
	const int natIndex = d->natModeCombo->findData(d->service->natMode());
	if (natIndex >= 0) {
		d->natModeCombo->setCurrentIndex(natIndex);
	}
	d->natStatusValue->setText(tcpMode
		? QStringLiteral("Режим TCP-комнаты: NAT/STUN и ICE не используются.")
		: d->service->natStatusText());
	if (!d->manualExternalEdit->hasFocus() && !tcpMode) {
		d->manualExternalEdit->setText(d->service->manualExternalAddress());
	}
	d->natCopyButton->setEnabled(!d->service->externalEndpointText().isEmpty());
	d->updating = false;

	const bool running = d->service->isRunning();
	d->statusValue->setText(running ? QStringLiteral("Включён")
		: QStringLiteral("Выключен"));
	d->peerIdValue->setText(QString::fromLatin1(d->service->localPeerId()));
	d->portValue->setText(QString::number(d->service->localPort()));
	refreshPeers();
}

void CollabNetworkWidget::refreshPeers() {
	if (!d->service || !d->peersList) {
		return;
	}
	QSet<QString> discoveredIds;
	for (const auto& peer : d->service->discoveredPeers()) {
		const QString id = QString::fromLatin1(peer.id);
		discoveredIds.insert(id);
		auto& row = d->rows[id];
		row.peer = peer;
		if (!row.connected && !row.connecting) {
			row.status = row.requested ? QStringLiteral("отключен")
				: QStringLiteral("не подключён");
		}
	}
	QSet<QString> connectedIds;
	for (const auto& session : d->service->peers()) {
		const QString id = QString::fromLatin1(session.id);
		connectedIds.insert(id);
		auto& row = d->rows[id];
		if (row.peer.id.isEmpty()) {
			row.peer.id = session.id;
			row.peer.displayName = session.displayName;
		}
		row.connected = true;
		row.connecting = false;
		row.requested = true;
		row.lobby = d->host && d->host->isLobbyApproved(session.id);
		row.status = row.lobby ? QStringLiteral("в лобби")
			: QStringLiteral("в гостевой комнате");
	}
	for (auto it = d->rows.begin(); it != d->rows.end();) {
		if (!it->connected && !it->requested && !discoveredIds.contains(it.key())) {
			it = d->rows.erase(it);
		}
		else {
			if (!it->connected && !it->connecting
				&& !discoveredIds.contains(it.key())) {
				it->status = it->requested ? QStringLiteral("отключен")
					: QStringLiteral("не подключён");
			}
			++it;
		}
	}

	QStringList ids = d->rows.keys();
	std::sort(ids.begin(), ids.end());
	QString signature;
	for (const auto& id : ids) {
		signature += id + QLatin1Char('|') + d->rows.value(id).status
			+ QLatin1Char(';');
	}
	if (signature != d->lastSignature) {
		d->lastSignature = signature;
		const QSignalBlocker blocker(d->peersList);
		const QString selected = d->selectedPeer;
		d->peersList->clear();
		for (const auto& id : ids) {
			const auto& row = d->rows.value(id);
			const QString name = row.peer.displayName.isEmpty()
				? QStringLiteral("не проверено") : row.peer.displayName;
			const QString address = row.peer.address.toString();
			const QString where = address.isEmpty()
				? QString() : QStringLiteral("%1:%2").arg(address)
					.arg(row.peer.port);
			auto* item = new QListWidgetItem(QStringLiteral("%1  %2  [%3]")
				.arg(name, where, row.status), d->peersList);
			item->setData(Qt::UserRole, id);
			if (id == selected) {
				d->peersList->setCurrentItem(item);
			}
		}
		if (ids.isEmpty()) {
			d->peersList->addItem(QStringLiteral("Соседей нет"));
		}
		d->selectedPeer = selected;
	}
	updateLobbyButton();
}

void CollabNetworkWidget::connectSelectedPeer() {
	if (!d->service || d->selectedPeer.isEmpty()) {
		return;
	}
	auto it = d->rows.find(d->selectedPeer);
	if (it == d->rows.end()) {
		return;
	}
	if (it->connected) {
		if (it->lobby) {
			emit openLobbyRequested();
		}
		return;
	}
	if (it->connecting) {
		return;
	}
	QString error;
	if (!d->service->connectTo(it->peer.address, it->peer.port, QString(), &error)) {
		it->requested = true;
		it->connected = false;
		it->connecting = false;
		it->status = QStringLiteral("отключен");
		d->lastSignature.clear();
		refreshPeers();
		emit statusMessage(error.isEmpty()
			? QStringLiteral("Не удалось подключиться.") : error, true);
		return;
	}
	it->requested = true;
	it->connecting = true;
	it->status = QStringLiteral("подключение…");
	d->lastSignature.clear();
	refreshPeers();
}

void CollabNetworkWidget::updateLobbyButton() {
	if (!d->lobbyButton) {
		return;
	}
	const auto it = d->rows.constFind(d->selectedPeer);
	d->lobbyButton->setVisible(it != d->rows.constEnd()
		&& it->connected && it->lobby);
	if (d->chatButton) {
		d->chatButton->setVisible(it != d->rows.constEnd()
			&& it->connected && !it->lobby);
	}
}
