#include "Content/CollabModule/widgets/collab_network_widget.h"
#include "Libs/CollabNet/collab_network_service.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/services/collab_room_host_service.h"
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
#include <QGridLayout>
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
#include <QScrollArea>
#include <QSet>
#include <QSignalBlocker>
#include <QSpinBox>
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

	std::unique_ptr<CollabRoomHostService> ownedRoomHost;
	CollabRoomHostService* roomHost = nullptr;
	QPushButton* roomHostToggleButton = nullptr;
	QLabel* roomHostStatusLabel = nullptr;
	QSpinBox* roomHostPortSpin = nullptr;
	QLineEdit* roomHostBindEdit = nullptr;
	QComboBox* roomHostTlsModeCombo = nullptr;
	QLineEdit* roomHostCertEdit = nullptr;
	QLineEdit* roomHostKeyEdit = nullptr;
	QLineEdit* roomHostPasswordEdit = nullptr;
	QLabel* roomHostInsecureLabel = nullptr;
	QLabel* roomHostEndpointLabel = nullptr;
	QLabel* roomHostBindScopeLabel = nullptr;
	QLabel* roomHostPeerIdLabel = nullptr;
	QLabel* roomHostCertPinLabel = nullptr;
	QListWidget* roomHostRoomsList = nullptr;
	QLineEdit* roomHostNewRoomIdEdit = nullptr;
	QLineEdit* roomHostNewRoomNameEdit = nullptr;
	QCheckBox* roomHostOpenAccessCheck = nullptr;
	QPushButton* roomHostAddRoomButton = nullptr;
	QPlainTextEdit* roomHostLogView = nullptr;
	QString roomListSignature;

	~Private() {
		if (ownedRoomHost) {
			ownedRoomHost->disconnect();
			ownedRoomHost.reset();
		}
	}
};

CollabNetworkWidget::CollabNetworkWidget(CollabNetworkService* service,
	CollabHostService* host, QWidget* parent, CollabRoomHostService* roomHost)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	d->service = service;
	d->host = host;
	d->roomHost = roomHost;
	if (!d->roomHost) {
		d->ownedRoomHost = std::make_unique<CollabRoomHostService>(
			nullptr, host, nullptr);
		d->roomHost = d->ownedRoomHost.get();
	}

	auto* tabs = new QTabWidget(this);

	auto* networkTab = new QWidget(tabs);
	auto* networkLayout = new QVBoxLayout(networkTab);
	networkLayout->setContentsMargins(10, 10, 10, 10);
	networkLayout->setSpacing(8);

	auto* modeGroup = new QGroupBox(QStringLiteral("Режим узла"), networkTab);
	auto* networkHeader = new QHBoxLayout(modeGroup);
	d->enabledCheck = new QCheckBox(QStringLiteral("Сетевой режим (узел Collab)"), modeGroup);
	networkHeader->addWidget(d->enabledCheck);
	d->discoveryCheck = new QCheckBox(
		QStringLiteral("Автообнаружение (LAN)"), modeGroup);
	d->discoveryCheck->setObjectName(
		QStringLiteral("CollabNetworkDiscoveryCheck"));
	d->discoveryCheck->setToolTip(QStringLiteral(
		"Автоматически искать узлы в локальной сети и объявлять себя маяком. "
		"По умолчанию выключено и не зависит от сетевого режима; "
		"подключение по адресу работает всегда."));
	networkHeader->addWidget(d->discoveryCheck);
	networkHeader->addStretch(1);
	networkLayout->addWidget(modeGroup);

	auto* transportGroup = new QGroupBox(
		QStringLiteral("Транспорт и подключение"), networkTab);
	auto* form = new QFormLayout(transportGroup);
	form->setContentsMargins(10, 10, 10, 10);
	d->statusValue = new QLabel(transportGroup);
	d->peerIdValue = new QLabel(transportGroup);
	d->portValue = new QLabel(transportGroup);
	d->peerIdValue->setTextInteractionFlags(Qt::TextSelectableByMouse);
	d->peerIdValue->setWordWrap(true);
	d->peerIdValue->setMinimumWidth(0);
	d->peerIdValue->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	form->addRow(QStringLiteral("Состояние"), d->statusValue);
	form->addRow(QStringLiteral("peerId узла"), d->peerIdValue);
	form->addRow(QStringLiteral("Порт узла"), d->portValue);

	d->transportCombo = new QComboBox(transportGroup);
	d->transportCombo->setObjectName(QStringLiteral("CollabNetworkTransport"));
	d->transportCombo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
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
	d->addressEdit = new QLineEdit(transportGroup);
	d->addressEdit->setObjectName(QStringLiteral("CollabNetworkAddressEdit"));
	d->addressEdit->setPlaceholderText(QStringLiteral("host:port сервера комнаты (tcp://… или tls://…)"));
	d->connectAddressButton = new QPushButton(QStringLiteral("Подключить"), transportGroup);
	d->connectAddressButton->setObjectName(QStringLiteral("CollabNetworkConnectAddress"));
	addressRow->addWidget(d->addressEdit, 1);
	addressRow->addWidget(d->connectAddressButton);
	form->addRow(QStringLiteral("Адрес комнаты"), addressRow);
	d->tcpModeInfoLabel = new QLabel(QStringLiteral(
		"TCP-режим комнаты: используйте адрес сервера host:port. Настройки GNS P2P/ICE, "
		"ручного сигналинга и NAT-маппинга в этом режиме не применяются."), transportGroup);
	d->tcpModeInfoLabel->setObjectName(QStringLiteral("CollabNetworkTcpModeInfo"));
	d->tcpModeInfoLabel->setWordWrap(true);
	d->tcpModeInfoLabel->setVisible(false);
	form->addRow(d->tcpModeInfoLabel);
	networkLayout->addWidget(transportGroup);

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
	manualExternalRow->addWidget(new QLabel(QStringLiteral("Внешний адрес вручную:"), natGroup));
	d->manualExternalEdit = new QLineEdit(natGroup);
	d->manualExternalEdit->setObjectName(QStringLiteral("CollabManualExternalAddress"));
	d->manualExternalEdit->setPlaceholderText(QStringLiteral("Свой внешний host:port (если известен)"));
	d->manualExternalEdit->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	auto* manualExternalApply = d->manualExternalApplyButton = new QPushButton(QStringLiteral("Задать"), natGroup);
	manualExternalApply->setObjectName(QStringLiteral("CollabManualExternalApply"));
	manualExternalRow->addWidget(d->manualExternalEdit, 1);
	manualExternalRow->addWidget(manualExternalApply);
	natLayout->addLayout(manualExternalRow);
	d->natStatusValue = new QLabel(natGroup);
	d->natStatusValue->setObjectName(QStringLiteral("CollabNetworkNatStatus"));
	d->natStatusValue->setWordWrap(true);
	d->natStatusValue->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	natLayout->addWidget(d->natStatusValue);
	auto* natButtons = new QHBoxLayout();
	auto* natRefresh = d->natRefreshButton = new QPushButton(QStringLiteral("Обновить NAT"), natGroup);
	natRefresh->setObjectName(QStringLiteral("CollabNetworkNatRefresh"));
	natRefresh->setToolTip(QStringLiteral("Обновить маппинг NAT (UPnP / NAT-PMP) и повторить STUN-запрос"));
	d->natCopyButton = new QPushButton(QStringLiteral("Копировать адрес"), natGroup);
	d->natCopyButton->setObjectName(QStringLiteral("CollabNetworkNatCopyEndpoint"));
	d->natCopyButton->setToolTip(QStringLiteral("Скопировать внешний адрес host:port"));
	auto* manualCodeButton = d->manualCodeButton = new QPushButton(QStringLiteral("Ручной ICE-код…"), natGroup);
	manualCodeButton->setObjectName(QStringLiteral("CollabNetworkManualCode"));
	manualCodeButton->setToolTip(QStringLiteral(
		"Ручной обмен кодами сигналинга RCSI1 без общего сервера"));
	natButtons->addWidget(natRefresh);
	natButtons->addWidget(d->natCopyButton);
	natButtons->addWidget(manualCodeButton);
	natButtons->addStretch(1);
	natLayout->addLayout(natButtons);
	networkLayout->addWidget(natGroup);

	auto* sectionsGroup = new QGroupBox(
		QStringLiteral("Разделы и отладка"), networkTab);
	auto* sectionsGrid = new QGridLayout(sectionsGroup);
	auto makeNavButton = [sectionsGroup](const QString& text, const QString& tip) {
		auto* button = new QPushButton(text, sectionsGroup);
		button->setToolTip(tip);
		button->setAccessibleName(tip.isEmpty() ? text : tip);
		button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		button->setMinimumHeight(32);
		return button;
	};
	auto* servicesButton = makeNavButton(
		QStringLiteral("Сервисы"), QStringLiteral("Сервисы"));
	servicesButton->setToolTip(QStringLiteral("Перейти к сервисам"));
	auto* lobbyButton = makeNavButton(
		QStringLiteral("Лобби"), QStringLiteral("Лобби"));
	lobbyButton->setToolTip(QStringLiteral("Открыть лобби"));
	auto* guestButton = makeNavButton(
		QStringLiteral("Гостевая комната"), QStringLiteral("Гостевая комната"));
	guestButton->setToolTip(QStringLiteral("Открыть гостевую комнату"));
	auto* auditButton = makeNavButton(
		QStringLiteral("Аудит"), QStringLiteral("Аудит"));
	auditButton->setToolTip(QStringLiteral("Аудит сервера и встроенного сервера комнат"));
	auto* invitesButton = makeNavButton(
		QStringLiteral("Приглашения"), QStringLiteral("Приглашения"));
	invitesButton->setToolTip(QStringLiteral("Выданные приглашения и их статусы"));
	auto* devToolsButton = new QToolButton(sectionsGroup);
	devToolsButton->setObjectName(QStringLiteral("CollabNetworkDevTools"));
	devToolsButton->setText(QStringLiteral("DevTools"));
	devToolsButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	devToolsButton->setToolTip(QStringLiteral("Открыть отладку сетевых событий Collab"));
	devToolsButton->setAccessibleName(QStringLiteral("DevTools"));
	devToolsButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	devToolsButton->setMinimumHeight(32);
	sectionsGrid->addWidget(servicesButton, 0, 0);
	sectionsGrid->addWidget(lobbyButton, 0, 1);
	sectionsGrid->addWidget(guestButton, 0, 2);
	sectionsGrid->addWidget(auditButton, 1, 0);
	sectionsGrid->addWidget(invitesButton, 1, 1);
	sectionsGrid->addWidget(devToolsButton, 1, 2);
	networkLayout->addWidget(sectionsGroup);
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
	auto* refreshButton = new QPushButton(QStringLiteral("Обновить"), peersTab);
	refreshButton->setToolTip(QStringLiteral("Обновить список соседей"));
	refreshButton->setAccessibleName(QStringLiteral("Обновить"));
	d->lobbyButton = new QPushButton(QStringLiteral("🏠 В лобби"), peersTab);
	d->lobbyButton->setToolTip(QStringLiteral("Открыть лобби узла"));
	d->lobbyButton->setAccessibleName(QStringLiteral("В лобби"));
	d->lobbyButton->setVisible(false);
	d->chatButton = new QPushButton(QStringLiteral("💬 Чат с гостем"), peersTab);
	d->chatButton->setToolTip(QStringLiteral("Чат с гостем до входа в лобби"));
	d->chatButton->setAccessibleName(QStringLiteral("Чат с гостем"));
	d->chatButton->setVisible(false);
	auto* clearLogButton = new QPushButton(QStringLiteral("Очистить журнал"), peersTab);
	clearLogButton->setToolTip(QStringLiteral("Очистить журнал подключений"));
	clearLogButton->setAccessibleName(QStringLiteral("Очистить журнал"));
	auto* helpButton = new QPushButton(QStringLiteral("Справка"), peersTab);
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

	// Вкладка встроенного сервера комнат в отдельном порту TCP/TLS: стек CollabRoom,
	// независимый от GNS-сети узла выше. Внутри QScrollArea, чтобы форма не
	// растягивала главное окно.
	auto* roomHostPage = new QWidget(tabs);
	auto* roomHostOuterLayout = new QVBoxLayout(roomHostPage);
	roomHostOuterLayout->setContentsMargins(0, 0, 0, 0);
	auto* roomHostScroll = new QScrollArea(roomHostPage);
	roomHostScroll->setWidgetResizable(true);
	roomHostScroll->setFrameShape(QFrame::NoFrame);
	auto* roomHostContent = new QWidget(roomHostScroll);
	auto* roomHostLayout = new QVBoxLayout(roomHostContent);
	roomHostLayout->setContentsMargins(10, 10, 10, 10);
	roomHostLayout->setSpacing(8);

	auto* roomHostTopGroup = new QGroupBox(
		QStringLiteral("Встроенный сервер комнат (CollabRoom поверх TCP/TLS)"), roomHostContent);
	auto* roomHostTopLayout = new QVBoxLayout(roomHostTopGroup);
	auto* roomHostTopRow = new QHBoxLayout();
	d->roomHostToggleButton = new QPushButton(
		QStringLiteral("Запустить сервер комнат"), roomHostTopGroup);
	d->roomHostToggleButton->setObjectName(QStringLiteral("CollabRoomHostToggleButton"));
	d->roomHostToggleButton->setMinimumHeight(32);
	roomHostTopRow->addWidget(d->roomHostToggleButton);
	auto* roomHostOpenAuditButton = new QPushButton(
		QStringLiteral("Аудит сервера"), roomHostTopGroup);
	roomHostOpenAuditButton->setObjectName(QStringLiteral("CollabRoomHostOpenAuditButton"));
	roomHostOpenAuditButton->setToolTip(
		QStringLiteral("Открыть документ «Аудит» с записями roomhost.* этого сервера"));
	roomHostTopRow->addWidget(roomHostOpenAuditButton);
	auto* roomHostOpenDevToolsButton = new QPushButton(
		QStringLiteral("DevTools"), roomHostTopGroup);
	roomHostOpenDevToolsButton->setObjectName(QStringLiteral("CollabRoomHostOpenDevToolsButton"));
	roomHostOpenDevToolsButton->setToolTip(
		QStringLiteral("Открыть «Отладка Collab» с расшифрованными пакетами этой комнаты"));
	roomHostTopRow->addWidget(roomHostOpenDevToolsButton);
	roomHostTopRow->addStretch(1);
	roomHostTopLayout->addLayout(roomHostTopRow);
	d->roomHostStatusLabel = new QLabel(roomHostTopGroup);
	d->roomHostStatusLabel->setObjectName(QStringLiteral("CollabRoomHostStatusLabel"));
	d->roomHostStatusLabel->setWordWrap(true);
	d->roomHostStatusLabel->setMinimumWidth(0);
	d->roomHostStatusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	roomHostTopLayout->addWidget(d->roomHostStatusLabel);
	auto* roomHostExplain = new QLabel(QStringLiteral(
		"Сервер работает на отдельном порту параллельно с сетью узла (GNS и др.) и не "
		"занимает её транспорт. Вкладку можно закрыть — сервер продолжит работу."), roomHostTopGroup);
	roomHostExplain->setWordWrap(true);
	roomHostExplain->setMinimumWidth(0);
	roomHostTopLayout->addWidget(roomHostExplain);
	roomHostLayout->addWidget(roomHostTopGroup);

	auto* roomHostParamsGroup = new QGroupBox(
		QStringLiteral("Параметры сервера (применяются при запуске)"), roomHostContent);
	auto* roomHostForm = new QFormLayout(roomHostParamsGroup);
	d->roomHostPortSpin = new QSpinBox(roomHostParamsGroup);
	d->roomHostPortSpin->setObjectName(QStringLiteral("CollabRoomHostPortSpin"));
	d->roomHostPortSpin->setRange(0, 65535);
	d->roomHostPortSpin->setSpecialValueText(QStringLiteral("Авто (свободный порт)"));
	d->roomHostPortSpin->setValue(49000);
	roomHostForm->addRow(QStringLiteral("Порт TCP:"), d->roomHostPortSpin);
	d->roomHostBindEdit = new QLineEdit(QStringLiteral("0.0.0.0"), roomHostParamsGroup);
	d->roomHostBindEdit->setObjectName(QStringLiteral("CollabRoomHostBindEdit"));
	d->roomHostBindEdit->setToolTip(QStringLiteral(
		"0.0.0.0 — слушать все интерфейсы IPv4 (нужно для доступа с телефона/LAN); "
		"127.0.0.1 — только этот компьютер"));
	roomHostForm->addRow(QStringLiteral("Адрес привязки:"), d->roomHostBindEdit);
	d->roomHostTlsModeCombo = new QComboBox(roomHostParamsGroup);
	d->roomHostTlsModeCombo->setObjectName(QStringLiteral("CollabRoomHostTlsModeCombo"));
	d->roomHostTlsModeCombo->addItem(QStringLiteral("TLS (рекомендуется; сертификат PEM)"),
		QStringLiteral("tls"));
	d->roomHostTlsModeCombo->addItem(QStringLiteral("Plain TCP без шифрования (dev LAN)"),
		QStringLiteral("plain"));
	roomHostForm->addRow(QStringLiteral("Защита канала:"), d->roomHostTlsModeCombo);
	d->roomHostCertEdit = new QLineEdit(roomHostParamsGroup);
	d->roomHostCertEdit->setObjectName(QStringLiteral("CollabRoomHostCertEdit"));
	d->roomHostCertEdit->setPlaceholderText(
		QStringLiteral("Пусто — встроенный dev-сертификат"));
	roomHostForm->addRow(QStringLiteral("Сертификат PEM:"), d->roomHostCertEdit);
	d->roomHostKeyEdit = new QLineEdit(roomHostParamsGroup);
	d->roomHostKeyEdit->setObjectName(QStringLiteral("CollabRoomHostKeyEdit"));
	d->roomHostKeyEdit->setPlaceholderText(
		QStringLiteral("Пусто — встроенный dev-ключ"));
	roomHostForm->addRow(QStringLiteral("Ключ PEM:"), d->roomHostKeyEdit);
	d->roomHostPasswordEdit = new QLineEdit(roomHostParamsGroup);
	d->roomHostPasswordEdit->setObjectName(QStringLiteral("CollabRoomHostPasswordEdit"));
	d->roomHostPasswordEdit->setEchoMode(QLineEdit::Password);
	d->roomHostPasswordEdit->setPlaceholderText(
		QStringLiteral("Пароль комнаты (необязательно, хранится только в памяти)"));
	roomHostForm->addRow(QStringLiteral("Пароль комнаты:"), d->roomHostPasswordEdit);
	d->roomHostInsecureLabel = new QLabel(QStringLiteral(
		"⚠ Открытый TCP без TLS: трафик не защищён на транспорте. Только для теста в LAN. "
		"В клиенте чата выберите «Plain TCP без шифрования (тест в LAN)»."), roomHostParamsGroup);
	d->roomHostInsecureLabel->setObjectName(QStringLiteral("CollabRoomHostInsecureLabel"));
	d->roomHostInsecureLabel->setStyleSheet(QStringLiteral("color: #b26a00; font-weight: bold;"));
	d->roomHostInsecureLabel->setWordWrap(true);
	d->roomHostInsecureLabel->setVisible(false);
	roomHostForm->addRow(d->roomHostInsecureLabel);
	roomHostLayout->addWidget(roomHostParamsGroup);

	auto* clientParamsGroup = new QGroupBox(
		QStringLiteral("Параметры для клиента RedComplex Chat"), roomHostContent);
	auto* clientParamsForm = new QFormLayout(clientParamsGroup);
	d->roomHostEndpointLabel = new QLabel(QStringLiteral("—"), clientParamsGroup);
	d->roomHostEndpointLabel->setObjectName(QStringLiteral("CollabRoomHostEndpointLabel"));
	d->roomHostPeerIdLabel = new QLabel(QStringLiteral("—"), clientParamsGroup);
	d->roomHostPeerIdLabel->setObjectName(QStringLiteral("CollabRoomHostPeerIdLabel"));
	d->roomHostCertPinLabel = new QLabel(QStringLiteral("—"), clientParamsGroup);
	d->roomHostCertPinLabel->setObjectName(QStringLiteral("CollabRoomHostCertPinLabel"));
	for (QLabel* valueLabel : { d->roomHostEndpointLabel, d->roomHostPeerIdLabel,
		d->roomHostCertPinLabel }) {
		valueLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
		valueLabel->setWordWrap(true);
		valueLabel->setMinimumWidth(0);
		valueLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	}
	auto addCopyRow = [this, clientParamsForm, clientParamsGroup](const QString& caption,
		QLabel* valueLabel) {
		auto* rowWidget = new QWidget(clientParamsGroup);
		auto* rowLayout = new QHBoxLayout(rowWidget);
		rowLayout->setContentsMargins(0, 0, 0, 0);
		rowLayout->addWidget(valueLabel, 1);
		auto* copyButton = new QPushButton(QStringLiteral("Копировать"), rowWidget);
		copyButton->setToolTip(QStringLiteral("Скопировать значение в буфер обмена"));
		copyButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
		QObject::connect(copyButton, &QPushButton::clicked, this, [this, valueLabel] {
			if (!valueLabel->text().isEmpty() && valueLabel->text() != QStringLiteral("—")) {
				QGuiApplication::clipboard()->setText(valueLabel->text());
				emit statusMessage(QStringLiteral("Скопировано в буфер обмена."), false);
			}
		});
		rowLayout->addWidget(copyButton);
		clientParamsForm->addRow(caption, rowWidget);
	};
	addCopyRow(QStringLiteral("Адрес (host:port):"), d->roomHostEndpointLabel);
	d->roomHostBindScopeLabel = new QLabel(QStringLiteral("—"), clientParamsGroup);
	d->roomHostBindScopeLabel->setObjectName(QStringLiteral("CollabRoomHostBindScopeLabel"));
	d->roomHostBindScopeLabel->setWordWrap(true);
	d->roomHostBindScopeLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
	d->roomHostBindScopeLabel->setMinimumWidth(0);
	d->roomHostBindScopeLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	clientParamsForm->addRow(d->roomHostBindScopeLabel);
	addCopyRow(QStringLiteral("ID сервера (peerId):"), d->roomHostPeerIdLabel);
	addCopyRow(QStringLiteral("Pin сертификата (SHA-256):"), d->roomHostCertPinLabel);
	auto* clientHintLabel = new QLabel(QStringLiteral(
		"В клиенте чата выберите «TLS: pin отпечатка сертификата» и вставьте pin из строки "
		"выше (либо «TLS: проверка CA сертификата» со своим CA PEM), укажите «ID сервера» "
		"и пароль комнаты, если он задан. Эмулятор Android обращается к ПК по 10.0.2.2, "
		"физический телефон — по реальному LAN-IP этого компьютера."), clientParamsGroup);
	clientHintLabel->setWordWrap(true);
	clientHintLabel->setMinimumWidth(0);
	clientParamsForm->addRow(clientHintLabel);
	roomHostLayout->addWidget(clientParamsGroup);

	auto* roomsGroup = new QGroupBox(
		QStringLiteral("Комнаты этого сервера"), roomHostContent);
	auto* roomsGroupLayout = new QVBoxLayout(roomsGroup);
	d->roomHostRoomsList = new QListWidget(roomsGroup);
	d->roomHostRoomsList->setObjectName(QStringLiteral("CollabRoomHostRoomsList"));
	d->roomHostRoomsList->setMinimumHeight(72);
	d->roomHostRoomsList->setMaximumHeight(180);
	roomsGroupLayout->addWidget(d->roomHostRoomsList);
	auto* newRoomForm = new QFormLayout();
	d->roomHostNewRoomIdEdit = new QLineEdit(
		QStringLiteral("chat-main"), roomsGroup);
	d->roomHostNewRoomIdEdit->setObjectName(QStringLiteral("CollabRoomHostNewRoomIdEdit"));
	d->roomHostNewRoomNameEdit = new QLineEdit(
		QStringLiteral("Общий чат"), roomsGroup);
	d->roomHostNewRoomNameEdit->setObjectName(QStringLiteral("CollabRoomHostNewRoomNameEdit"));
	newRoomForm->addRow(QStringLiteral("ID комнаты (serviceId):"), d->roomHostNewRoomIdEdit);
	newRoomForm->addRow(QStringLiteral("Название:"), d->roomHostNewRoomNameEdit);
	roomsGroupLayout->addLayout(newRoomForm);
	auto* roomsBottomRow = new QHBoxLayout();
	d->roomHostOpenAccessCheck = new QCheckBox(
		QStringLiteral("Открытый вход (chat.read/chat.send для всех)"), roomsGroup);
	d->roomHostOpenAccessCheck->setObjectName(QStringLiteral("CollabRoomHostOpenAccessCheck"));
	d->roomHostOpenAccessCheck->setChecked(true);
	roomsBottomRow->addWidget(d->roomHostOpenAccessCheck);
	d->roomHostAddRoomButton = new QPushButton(
		QStringLiteral("Добавить / обновить"), roomsGroup);
	d->roomHostAddRoomButton->setObjectName(QStringLiteral("CollabRoomHostAddRoomButton"));
	roomsBottomRow->addWidget(d->roomHostAddRoomButton);
	roomsBottomRow->addStretch(1);
	roomsGroupLayout->addLayout(roomsBottomRow);
	roomHostLayout->addWidget(roomsGroup);

	auto* hostLogGroup = new QGroupBox(
		QStringLiteral("Журнал сервера комнат"), roomHostContent);
	auto* hostLogLayout = new QVBoxLayout(hostLogGroup);
	d->roomHostLogView = new QPlainTextEdit(hostLogGroup);
	d->roomHostLogView->setObjectName(QStringLiteral("CollabRoomHostLogView"));
	d->roomHostLogView->setReadOnly(true);
	d->roomHostLogView->setMinimumHeight(80);
	d->roomHostLogView->setMaximumHeight(140);
	hostLogLayout->addWidget(d->roomHostLogView);
	roomHostLayout->addWidget(hostLogGroup);
	roomHostLayout->addStretch(1);

	roomHostScroll->setWidget(roomHostContent);
	roomHostOuterLayout->addWidget(roomHostScroll);
	tabs->addTab(roomHostPage, QStringLiteral("Сервер комнат"));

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

	connect(d->roomHostToggleButton, &QPushButton::clicked, this, [this] {
		if (!d->roomHost) {
			return;
		}
		if (d->roomHost->isRunning()) {
			d->roomHost->stop();
			emit statusMessage(QStringLiteral("Встроенный сервер комнат остановлен."), false);
		}
		else {
			CollabRoomHostConfig cfg;
			cfg.bindAddress = d->roomHostBindEdit->text().trimmed();
			cfg.port = static_cast<quint16>(d->roomHostPortSpin->value());
			cfg.insecurePlainTcp = d->roomHostTlsModeCombo->currentData().toString()
				== QLatin1String("plain");
			cfg.tlsCertFile = d->roomHostCertEdit->text().trimmed();
			cfg.tlsKeyFile = d->roomHostKeyEdit->text().trimmed();
			cfg.roomPassword = d->roomHostPasswordEdit->text();
			QString error;
			if (!d->roomHost->start(cfg, &error)) {
				emit statusMessage(QStringLiteral("Не удалось запустить сервер комнат: %1")
					.arg(error), true);
				d->roomHostStatusLabel->setText(
					QStringLiteral("Ошибка запуска: %1").arg(error));
			}
			else {
				emit statusMessage(QStringLiteral(
					"Встроенный сервер комнат запущен на порту %1. Параметры для клиента — ниже.")
					.arg(d->roomHost->localPort()), false);
			}
		}
		refreshRoomHost();
	});
	connect(roomHostOpenAuditButton, &QPushButton::clicked, this,
		&CollabNetworkWidget::openAuditRequested);
	connect(roomHostOpenDevToolsButton, &QPushButton::clicked, this,
		&CollabNetworkWidget::openDevToolsRequested);
	connect(d->roomHostTlsModeCombo, &QComboBox::currentIndexChanged, this,
		[this](int) { refreshRoomHost(); });
	connect(d->roomHostAddRoomButton, &QPushButton::clicked, this, [this] {
		if (!d->roomHost) {
			return;
		}
		QString error;
		if (!d->roomHost->addOrUpdateChatRoom(
			d->roomHostNewRoomIdEdit->text(),
			d->roomHostNewRoomNameEdit->text(),
			d->roomHostOpenAccessCheck->isChecked(), &error)) {
			emit statusMessage(QStringLiteral("Комната не сохранена: %1").arg(error), true);
			return;
		}
		emit statusMessage(QStringLiteral("Комната %1 сохранена на сервере.")
			.arg(d->roomHostNewRoomIdEdit->text().trimmed()), false);
		refreshRoomHost();
	});
	if (d->roomHost) {
		connect(d->roomHost, &CollabRoomHostService::statusChanged, this,
			&CollabNetworkWidget::refreshRoomHost);
		connect(d->roomHost, &CollabRoomHostService::clientsChanged, this,
			&CollabNetworkWidget::refreshRoomHost);
		connect(d->roomHost, &CollabRoomHostService::roomsChanged, this,
			&CollabNetworkWidget::refreshRoomHost);
		connect(d->roomHost, &CollabRoomHostService::logMessage, this,
			[this](const QString& message) {
				if (d->roomHostLogView) {
					d->roomHostLogView->appendPlainText(QStringLiteral("%1  %2")
						.arg(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")),
							message));
				}
			});
	}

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
	refreshRoomHost();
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

void CollabNetworkWidget::refreshRoomHost() {
	if (!d->roomHost || !d->roomHostToggleButton) {
		return;
	}
	const bool running = d->roomHost->isRunning();
	const bool plainTcp = d->roomHostTlsModeCombo->currentData().toString()
		== QLatin1String("plain");

	d->roomHostToggleButton->setText(running
		? QStringLiteral("Остановить сервер комнат")
		: QStringLiteral("Запустить сервер комнат"));
	if (running) {
		d->roomHostStatusLabel->setText(QStringLiteral(
			"Работает на порту %1 · подключено клиентов: %2 · защита: %3")
			.arg(d->roomHost->localPort())
			.arg(d->roomHost->connectedClientCount())
			.arg(d->roomHost->certificatePinSha256Hex().isEmpty()
				? QStringLiteral("plain TCP (без TLS)") : QStringLiteral("TLS")));
	}
	else if (!d->roomHostStatusLabel->text().startsWith(QStringLiteral("Ошибка"))) {
		d->roomHostStatusLabel->setText(QStringLiteral("Сервер остановлен."));
	}
	else if (d->roomHostStatusLabel->text().startsWith(QStringLiteral("Ошибка"))) {
		// Сохраняем текст последней ошибки до следующей попытки запуска.
	}

	d->roomHostPortSpin->setEnabled(!running);
	d->roomHostBindEdit->setEnabled(!running);
	d->roomHostTlsModeCombo->setEnabled(!running);
	d->roomHostCertEdit->setEnabled(!running && !plainTcp);
	d->roomHostKeyEdit->setEnabled(!running && !plainTcp);
	d->roomHostPasswordEdit->setEnabled(!running);
	d->roomHostInsecureLabel->setVisible(plainTcp);
	d->roomHostAddRoomButton->setEnabled(running);
	d->roomHostNewRoomIdEdit->setEnabled(running);
	d->roomHostNewRoomNameEdit->setEnabled(running);

	d->roomHostEndpointLabel->setText(running
		? d->roomHost->serverEndpointHint() : QStringLiteral("— (сервер остановлен)"));
	if (running) {
		const QStringList endpoints = d->roomHost->serverEndpointHints();
		QStringList lanEndpoints;
		for (const QString& endpoint : endpoints) {
			if (!endpoint.startsWith(QStringLiteral("127.0.0.1:"))
				&& !endpoint.startsWith(QStringLiteral("[::1]:"))) {
				lanEndpoints.append(endpoint);
			}
		}
		const QString portStr = QString::number(d->roomHost->localPort());
		const QString loopback = QStringLiteral("127.0.0.1:%1").arg(portStr);
		if (lanEndpoints.isEmpty()) {
			d->roomHostBindScopeLabel->setStyleSheet(
				QStringLiteral("color: #b26a00; font-weight: bold;"));
			d->roomHostBindScopeLabel->setText(QStringLiteral(
				"Сервер слушает только %1 — из локальной сети (LAN) он НЕДОСТУПЕН. "
				"Чтобы открыть доступ из LAN, остановите сервер и задайте в поле "
				"«Адрес привязки» значение 0.0.0.0.")
				.arg(endpoints.value(0, loopback)));
		}
		else {
			d->roomHostBindScopeLabel->setStyleSheet(QString());
			d->roomHostBindScopeLabel->setText(QStringLiteral(
				"Доступен из локальной сети (LAN) по: %1\n"
				"На этом ПК (loopback): %2 · Для Android-эмулятора на этом ПК: 10.0.2.2:%3")
				.arg(lanEndpoints.join(QStringLiteral(", ")), loopback, portStr));
		}
	}
	else {
		d->roomHostBindScopeLabel->setStyleSheet(QString());
		d->roomHostBindScopeLabel->setText(QStringLiteral(
			"После запуска здесь будут показаны LAN-адреса и loopback-адрес сервера."));
	}
	d->roomHostPeerIdLabel->setText(running
		? QString::fromLatin1(d->roomHost->localPeerIdHex()) : QStringLiteral("—"));
	const QString pinHex = running ? d->roomHost->certificatePinSha256Hex() : QString();
	d->roomHostCertPinLabel->setText(pinHex.isEmpty()
		? (running ? QStringLiteral("— (TLS выключен)") : QStringLiteral("—"))
		: pinHex);

	QStringList ids;
	const auto rooms = d->roomHost->roomsSummary();
	for (const auto& room : rooms) {
		ids.append(room.id);
	}
	std::sort(ids.begin(), ids.end());
	QString signature;
	for (const QString& id : ids) {
		signature += id + QLatin1Char(';');
	}
	for (const auto& room : rooms) {
		signature += QStringLiteral("%1:%2/%3/%4|")
			.arg(room.name).arg(room.peers).arg(room.chatSubscribers)
			.arg(room.chatMessages);
	}
	if (signature != d->roomListSignature) {
		d->roomListSignature = signature;
		const QString selected = d->roomHostRoomsList->currentItem()
			? d->roomHostRoomsList->currentItem()->data(Qt::UserRole).toString()
			: QString();
		const QSignalBlocker blocker(d->roomHostRoomsList);
		d->roomHostRoomsList->clear();
		for (const auto& room : rooms) {
			auto* item = new QListWidgetItem(QStringLiteral(
				"%1 (%2) — подписчиков чата: %3, участников: %4, сообщений в журнале: %5")
				.arg(room.name, room.id).arg(room.chatSubscribers)
				.arg(room.peers).arg(room.chatMessages), d->roomHostRoomsList);
			item->setData(Qt::UserRole, room.id);
			if (room.id == selected) {
				d->roomHostRoomsList->setCurrentItem(item);
			}
		}
		if (rooms.isEmpty()) {
			d->roomHostRoomsList->addItem(running
				? QStringLiteral("Комнат пока нет — добавьте ниже.")
				: QStringLiteral("Сервер остановлен."));
		}
	}
}
