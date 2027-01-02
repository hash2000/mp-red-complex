#include "mobile_chat_widget.h"

#include "Content/ChatClientModule/widgets/chat_client_ui_controller.h"
#include "Libs/ChatWidgets/chat_input.h"
#include "Libs/ChatWidgets/chat_widget.h"
#include "Libs/Feed/model/feed_model.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTextCursor>
#include <QTextDocument>
#include <QTime>
#include <QVBoxLayout>

namespace {

// На главном экране оставляем только краткую первую фразу ошибки (последняя строка
// о подключении), полный текст и инструкция остаются в окне журнала и подсказке.
QString briefErrorLine(const QString& text) {
  const QString trimmed = text.trimmed();
  const int sep = trimmed.indexOf(QStringLiteral(". "));
  if (sep > 0 && sep < 140) {
    return trimmed.left(sep + 1);
  }
  return trimmed.size() > 150
    ? trimmed.left(150) + QStringLiteral("…") : trimmed;
}

QString formatEndpointText(const ChatServerEndpoint& ep) {
  if (ep.host.contains(QLatin1Char(':'))) {
    return QStringLiteral("[%1]:%2").arg(ep.host).arg(ep.port);
  }
  return QStringLiteral("%1:%2").arg(ep.host).arg(ep.port);
}

bool parseEndpointsField(const QString& text, QVector<ChatServerEndpoint>* out,
  QString* error) {
  out->clear();
  const QStringList parts = text.split(QLatin1Char(','), Qt::SkipEmptyParts);
  for (const QString& part : parts) {
    const QString trimmed = part.trimmed();
    if (trimmed.isEmpty()) {
      continue;
    }
    ChatServerEndpoint ep;
    if (trimmed.startsWith(QLatin1Char('['))) {
      const int close = trimmed.indexOf(QLatin1Char(']'));
      if (close > 1 && trimmed.mid(close + 1).startsWith(QLatin1Char(':'))) {
        bool ok = false;
        const uint port = trimmed.mid(close + 2).toUInt(&ok);
        if (ok && port > 0 && port <= 65535) {
          ep = {trimmed.mid(1, close - 1), static_cast<quint16>(port)};
        }
      }
    } else {
      const int colon = trimmed.lastIndexOf(QLatin1Char(':'));
      if (colon > 0) {
        bool ok = false;
        const uint port = trimmed.mid(colon + 1).toUInt(&ok);
        if (ok && port > 0 && port <= 65535) {
          ep = {trimmed.left(colon).trimmed(), static_cast<quint16>(port)};
        }
      }
    }
    if (ep.host.isEmpty() || ep.port == 0) {
      if (error) {
        *error = QStringLiteral("Неверный формат дополнительного адреса: %1 (ожидается host:port)")
          .arg(trimmed);
      }
      return false;
    }
    out->append(ep);
  }
  return true;
}

QLabel* makeInlineErrorLabel(QWidget* parent) {
  auto* label = new QLabel(parent);
  label->setWordWrap(true);
  label->setStyleSheet(QStringLiteral("color: #ff8a80;"));
  label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  label->setMinimumWidth(0);
  label->setVisible(false);
  return label;
}

} // namespace

class MobileChatWidget::Private {
public:
  ChatClientUiController* controller = nullptr;
  QStackedWidget* stack = nullptr;

  QTabWidget* authTabs = nullptr;
  QLineEdit* loginUserEdit = nullptr;
  QLineEdit* loginPassEdit = nullptr;
  QLabel* loginErrorLabel = nullptr;
  QLineEdit* regUserEdit = nullptr;
  QLineEdit* regDisplayEdit = nullptr;
  QLineEdit* regPassEdit = nullptr;
  QLabel* regErrorLabel = nullptr;
  QPlainTextEdit* importSeedEdit = nullptr;
  QLineEdit* importUserEdit = nullptr;
  QLineEdit* importPassEdit = nullptr;
  QLabel* importErrorLabel = nullptr;

  QGroupBox* seedBox = nullptr;
  QLabel* seedWordsLabel = nullptr;
  QPushButton* seedCopyButton = nullptr;
  QPushButton* seedContinueButton = nullptr;

  QLineEdit* serverHostEdit = nullptr;
  QSpinBox* serverPortSpin = nullptr;
  QLineEdit* endpointsEdit = nullptr;
  QComboBox* tlsModeCombo = nullptr;
  QLineEdit* caCertEdit = nullptr;
  QLineEdit* pinEdit = nullptr;
  QLineEdit* expectedPeerEdit = nullptr;
  QLineEdit* roomPasswordEdit = nullptr;
  QLabel* connectErrorLabel = nullptr;
  QPushButton* connectButton = nullptr;
  QPushButton* serverBackToRoomsButton = nullptr;
  QPushButton* serverLogoutButton = nullptr;

  QListWidget* roomListWidget = nullptr;
  QLabel* roomTitleLabel = nullptr;
  QLabel* roomOutboxLabel = nullptr;
  QPushButton* backButton = nullptr;
  ChatWidget* chat = nullptr;
  QLabel* roomSendErrorLabel = nullptr;
  QString lastShownRoomId;

  QLabel* insecureBanner = nullptr;
  QLabel* lobbyStatusLabel = nullptr;
  QLabel* historyGapLabel = nullptr;
  QLabel* errorStatusLabel = nullptr;
  QDialog* logDialog = nullptr;
  QPushButton* openLogButton = nullptr;
  QPlainTextEdit* connectionLogView = nullptr;
  QLabel* logFilePathLabel = nullptr;
  QLabel* statusLabel = nullptr;
  QLabel* outboxStatusLabel = nullptr;

  void showInlineError(QLabel* label, const QString& text) {
    label->setText(text);
    label->setVisible(!text.isEmpty());
  }

  void populateServerFields() {
    const ChatClientConfig cfg = controller->clientConfig();
    serverHostEdit->setText(cfg.serverHost);
    serverPortSpin->setValue(cfg.serverPort > 0 ? cfg.serverPort : 49000);
    QStringList endpointTexts;
    for (const ChatServerEndpoint& ep : cfg.endpoints) {
      endpointTexts.append(formatEndpointText(ep));
    }
    endpointsEdit->setText(endpointTexts.join(QStringLiteral(", ")));

    QString tlsMode = QStringLiteral("tls-ca");
    if (cfg.tlsOptions.mode == TcpTlsMode::PlainTcp) {
      tlsMode = QStringLiteral("plain-dev");
    } else if (cfg.tlsOptions.allowInsecureDev) {
      tlsMode = QStringLiteral("insecure-tls");
    } else if (!cfg.tlsOptions.pinnedServerCertSha256.isEmpty()) {
      tlsMode = QStringLiteral("tls-pin");
    }
    const int modeIndex = tlsModeCombo->findData(tlsMode);
    if (modeIndex >= 0) {
      tlsModeCombo->setCurrentIndex(modeIndex);
    }

    caCertEdit->setText(cfg.tlsOptions.caCertificateFiles.value(0));
    const QByteArray pin = cfg.tlsOptions.pinnedServerCertSha256;
    pinEdit->setText(QString::fromLatin1(pin.size() == 32 ? pin.toHex() : pin));
    expectedPeerEdit->setText(cfg.expectedServerPeerIdHex);
    roomPasswordEdit->setText(controller->roomPasswordInMemory());
  }

  void populateRooms() {
    const QString previousId = roomListWidget->currentItem()
      ? roomListWidget->currentItem()->data(Qt::UserRole).toString()
      : QString();
    QSignalBlocker blocker(roomListWidget);
    roomListWidget->clear();

    const QVector<ChatRoomInfo> rooms = controller->rooms();
    int rowToSelect = rooms.isEmpty() ? -1 : 0;
    for (int i = 0; i < rooms.size(); ++i) {
      const ChatRoomInfo& info = rooms.at(i);
      if (!info.enabled) {
        continue;
      }
      const QString title = info.title.isEmpty() ? info.serviceId : info.title;
      auto* item = new QListWidgetItem(title, roomListWidget);
      item->setData(Qt::UserRole, info.serviceId);
      item->setSizeHint(QSize(80, 48));
      item->setToolTip(QStringLiteral("%1 (%2)").arg(title, info.serviceId));
      if (info.serviceId == previousId) {
        rowToSelect = roomListWidget->count() - 1;
      }
    }
    if (rowToSelect >= 0 && rowToSelect < roomListWidget->count()) {
      roomListWidget->setCurrentRow(rowToSelect);
    }
  }

  void openSelectedRoom() {
    QListWidgetItem* item = roomListWidget->currentItem();
    if (!item) {
      return;
    }
    controller->openRoom(item->data(Qt::UserRole).toString());
  }

  void refreshRoomHeader() {
    const QString activeId = controller->session()->activeServiceId();
    const QString title = controller->activeRoomTitle();
    roomTitleLabel->setText(title);
    roomTitleLabel->setToolTip(title);
    if (activeId != lastShownRoomId) {
      lastShownRoomId = activeId;
      showInlineError(roomSendErrorLabel, QString());
      chat->clearInput();
    }
  }

  void refreshStatus() {
    statusLabel->setText(controller->sessionStatusText());
    const int pending = controller->pendingOutboxCount();
    outboxStatusLabel->setText(pending > 0
      ? QStringLiteral("В очереди исходящих: %1").arg(pending)
      : QStringLiteral("Исходящие доставлены"));
    roomOutboxLabel->setText(pending > 0
      ? QStringLiteral("Неотправлено: %1").arg(pending) : QString());

    insecureBanner->setVisible(controller->isInsecureConnectionConfig());
    const bool guestWaiting = !controller->session()->isLobbyApproved();
    if (lobbyStatusLabel) {
      lobbyStatusLabel->setVisible(guestWaiting);
    }
    const bool activeConn = controller->hasActiveConnection();
    if (serverBackToRoomsButton) {
      serverBackToRoomsButton->setVisible(activeConn);
    }
    if (connectButton) {
      connectButton->setText(activeConn
        ? QStringLiteral("К списку чатов (уже подключено)")
        : QStringLiteral("Подключиться"));
    }
    const QString notice = controller->historyNotice();
    historyGapLabel->setText(notice);
    historyGapLabel->setVisible(!notice.isEmpty());

    const bool canSend = controller->session()->canSendInActiveRoom();
    chat->inputWidget()->setReadOnly(!canSend);
    chat->inputWidget()->setPlaceholderText(canSend
      ? QStringLiteral("Сообщение…")
      : QStringLiteral("Только чтение — нет права отправки"));

    errorStatusLabel->setText(briefErrorLine(controller->lastErrorText()));
    errorStatusLabel->setToolTip(controller->lastErrorText());
    errorStatusLabel->setVisible(!controller->lastErrorText().isEmpty());
  }

  void onPageChanged(int index) {
    stack->setCurrentIndex(index);
    if (index != static_cast<int>(ChatUiPage::Login)) {
      seedBox->setVisible(false);
    }
    if (index == static_cast<int>(ChatUiPage::ServerConnect)) {
      populateServerFields();
    } else if (index == static_cast<int>(ChatUiPage::RoomList)) {
      populateRooms();
    } else if (index == static_cast<int>(ChatUiPage::Room)) {
      chat->setOwnAuthor(controller->ownAuthorSubject());
      refreshRoomHeader();
    }
    refreshStatus();
  }

  QWidget* buildLoginPage(QWidget* parent) {
    auto* page = new QWidget(parent);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(6);

    authTabs = new QTabWidget(page);
    authTabs->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);

    auto* loginTab = new QWidget(authTabs);
    auto* loginForm = new QFormLayout(loginTab);
    loginForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
    loginForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    loginUserEdit = new QLineEdit(loginTab);
    loginUserEdit->setObjectName(QStringLiteral("loginUserEdit"));
    loginPassEdit = new QLineEdit(loginTab);
    loginPassEdit->setEchoMode(QLineEdit::Password);
    loginPassEdit->setObjectName(QStringLiteral("loginPassEdit"));
    loginErrorLabel = makeInlineErrorLabel(loginTab);
    auto* loginButton = new QPushButton(QStringLiteral("Войти"), loginTab);
    loginButton->setObjectName(QStringLiteral("loginButton"));
    loginForm->addRow(QStringLiteral("Имя пользователя"), loginUserEdit);
    loginForm->addRow(QStringLiteral("Пароль"), loginPassEdit);
    loginForm->addRow(loginButton);
    loginForm->addRow(loginErrorLabel);

    QObject::connect(loginButton, &QPushButton::clicked, loginTab, [this] {
      QString err;
      seedBox->setVisible(false);
      if (!controller->login(loginUserEdit->text(), loginPassEdit->text(), &err)) {
        showInlineError(loginErrorLabel, err);
      } else {
        showInlineError(loginErrorLabel, QString());
      }
    });

    auto* regTab = new QWidget(authTabs);
    auto* regForm = new QFormLayout(regTab);
    regForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
    regForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    regUserEdit = new QLineEdit(regTab);
    regUserEdit->setObjectName(QStringLiteral("regUserEdit"));
    regDisplayEdit = new QLineEdit(regTab);
    regDisplayEdit->setObjectName(QStringLiteral("regDisplayEdit"));
    regPassEdit = new QLineEdit(regTab);
    regPassEdit->setEchoMode(QLineEdit::Password);
    regPassEdit->setObjectName(QStringLiteral("regPassEdit"));
    regErrorLabel = makeInlineErrorLabel(regTab);
    auto* regButton = new QPushButton(QStringLiteral("Зарегистрироваться"), regTab);
    regButton->setObjectName(QStringLiteral("regButton"));
    regForm->addRow(QStringLiteral("Имя пользователя"), regUserEdit);
    regForm->addRow(QStringLiteral("Отображаемое имя"), regDisplayEdit);
    regForm->addRow(QStringLiteral("Пароль"), regPassEdit);
    regForm->addRow(regButton);
    regForm->addRow(regErrorLabel);

    QObject::connect(regButton, &QPushButton::clicked, regTab, [this] {
      QString err;
      QStringList words;
      if (!controller->registerUser(regUserEdit->text(), regPassEdit->text(),
          regDisplayEdit->text(), &words, &err)) {
        showInlineError(regErrorLabel, err);
      } else {
        showInlineError(regErrorLabel, QString());
      }
    });

    auto* importTab = new QWidget(authTabs);
    auto* importForm = new QFormLayout(importTab);
    importForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
    importForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    importSeedEdit = new QPlainTextEdit(importTab);
    importSeedEdit->setObjectName(QStringLiteral("importSeedEdit"));
    importSeedEdit->setPlaceholderText(QStringLiteral("12 слов через пробел"));
    importSeedEdit->setMaximumHeight(90);
    importUserEdit = new QLineEdit(importTab);
    importUserEdit->setObjectName(QStringLiteral("importUserEdit"));
    importPassEdit = new QLineEdit(importTab);
    importPassEdit->setEchoMode(QLineEdit::Password);
    importPassEdit->setObjectName(QStringLiteral("importPassEdit"));
    importErrorLabel = makeInlineErrorLabel(importTab);
    auto* importButton = new QPushButton(QStringLiteral("Импортировать и войти"), importTab);
    importButton->setObjectName(QStringLiteral("importButton"));
    importForm->addRow(QStringLiteral("Seed-фраза"), importSeedEdit);
    importForm->addRow(QStringLiteral("Имя пользователя"), importUserEdit);
    importForm->addRow(QStringLiteral("Пароль"), importPassEdit);
    importForm->addRow(importButton);
    importForm->addRow(importErrorLabel);

    QObject::connect(importButton, &QPushButton::clicked, importTab, [this] {
      QString err;
      seedBox->setVisible(false);
      if (!controller->importSeedPhrase(importSeedEdit->toPlainText(),
          importPassEdit->text(), importUserEdit->text(), &err)) {
        showInlineError(importErrorLabel, err);
      } else {
        showInlineError(importErrorLabel, QString());
      }
    });

    authTabs->addTab(loginTab, QStringLiteral("Вход"));
    authTabs->addTab(regTab, QStringLiteral("Регистрация"));
    authTabs->addTab(importTab, QStringLiteral("Импорт seed"));
    layout->addWidget(authTabs, 1);

    seedBox = new QGroupBox(QStringLiteral("Резервная копия seed-фразы"), page);
    seedBox->setObjectName(QStringLiteral("seedBackupBox"));
    auto* seedLayout = new QVBoxLayout(seedBox);
    seedWordsLabel = new QLabel(seedBox);
    seedWordsLabel->setObjectName(QStringLiteral("seedWordsLabel"));
    seedWordsLabel->setWordWrap(true);
    seedWordsLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    seedWordsLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    seedLayout->addWidget(seedWordsLabel);

    auto* seedHint = new QLabel(QStringLiteral(
      "Сохраните seed-фразу офлайн. Без неё и пароля доступ к истории не восстановить."), seedBox);
    seedHint->setWordWrap(true);
    seedLayout->addWidget(seedHint);

    auto* seedButtons = new QHBoxLayout();
    seedCopyButton = new QPushButton(QStringLiteral("Скопировать"), seedBox);
    seedCopyButton->setObjectName(QStringLiteral("seedCopyButton"));
    seedContinueButton = new QPushButton(QStringLiteral("Продолжить"), seedBox);
    seedContinueButton->setObjectName(QStringLiteral("seedContinueButton"));
    seedButtons->addWidget(seedCopyButton);
    seedButtons->addWidget(seedContinueButton, 1);
    seedLayout->addLayout(seedButtons);
    seedBox->setVisible(false);
    layout->addWidget(seedBox, 0);

    QObject::connect(seedCopyButton, &QPushButton::clicked, page, [this] {
      if (QClipboard* cb = QGuiApplication::clipboard()) {
        cb->setText(seedWordsLabel->text());
      }
    });
    QObject::connect(seedContinueButton, &QPushButton::clicked, page, [this] {
      controller->confirmSeedBackup();
    });
    return page;
  }

  QWidget* buildServerPage(QWidget* parent) {
    auto* scroll = new QScrollArea(parent);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);

    auto* formPage = new QWidget();
    auto* outer = new QVBoxLayout(formPage);
    auto* form = new QFormLayout();
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    serverHostEdit = new QLineEdit(formPage);
    serverHostEdit->setObjectName(QStringLiteral("serverHostEdit"));
    serverPortSpin = new QSpinBox(formPage);
    serverPortSpin->setObjectName(QStringLiteral("serverPortSpin"));
    serverPortSpin->setRange(1, 65535);
    endpointsEdit = new QLineEdit(formPage);
    endpointsEdit->setObjectName(QStringLiteral("endpointsEdit"));
    endpointsEdit->setPlaceholderText(QStringLiteral("host1:port1, host2:port2"));

    tlsModeCombo = new QComboBox(formPage);
    tlsModeCombo->setObjectName(QStringLiteral("tlsModeCombo"));
    tlsModeCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    tlsModeCombo->setMinimumContentsLength(14);
    tlsModeCombo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    tlsModeCombo->addItem(QStringLiteral("TLS: проверка CA сертификата"),
      QStringLiteral("tls-ca"));
    tlsModeCombo->addItem(QStringLiteral("TLS: pin отпечатка сертификата"),
      QStringLiteral("tls-pin"));
    tlsModeCombo->addItem(QStringLiteral("TLS без проверки сертификата (небезопасно)"),
      QStringLiteral("insecure-tls"));
    tlsModeCombo->addItem(QStringLiteral("Plain TCP без шифрования (тест в LAN)"),
      QStringLiteral("plain-dev"));

    caCertEdit = new QLineEdit(formPage);
    caCertEdit->setObjectName(QStringLiteral("caCertEdit"));
    caCertEdit->setPlaceholderText(QStringLiteral("Путь к PEM CA (необязательно)"));
    pinEdit = new QLineEdit(formPage);
    pinEdit->setObjectName(QStringLiteral("pinEdit"));
    pinEdit->setPlaceholderText(QStringLiteral("SHA-256 отпечаток сертификата (64 hex)"));
    expectedPeerEdit = new QLineEdit(formPage);
    expectedPeerEdit->setObjectName(QStringLiteral("expectedPeerEdit"));
    expectedPeerEdit->setPlaceholderText(QStringLiteral("Ожидаемый serverPeerId (hex)"));
    roomPasswordEdit = new QLineEdit(formPage);
    roomPasswordEdit->setObjectName(QStringLiteral("roomPasswordEdit"));
    roomPasswordEdit->setEchoMode(QLineEdit::Password);
    roomPasswordEdit->setPlaceholderText(QStringLiteral("Пароль комнаты (не сохраняется на диске)"));

    form->addRow(QStringLiteral("Сервер"), serverHostEdit);
    form->addRow(QStringLiteral("Порт"), serverPortSpin);
    form->addRow(QStringLiteral("Доп. адреса"), endpointsEdit);
    form->addRow(QStringLiteral("Режим защиты"), tlsModeCombo);
    form->addRow(QStringLiteral("CA сертификат"), caCertEdit);
    form->addRow(QStringLiteral("Pin сертификата"), pinEdit);
    form->addRow(QStringLiteral("ID сервера"), expectedPeerEdit);
    form->addRow(QStringLiteral("Пароль комнаты"), roomPasswordEdit);
    outer->addLayout(form);

    connectErrorLabel = makeInlineErrorLabel(formPage);
    connectErrorLabel->setObjectName(QStringLiteral("connectErrorLabel"));
    outer->addWidget(connectErrorLabel);

    serverBackToRoomsButton = new QPushButton(QStringLiteral("← К чатам"), formPage);
    serverBackToRoomsButton->setObjectName(QStringLiteral("serverBackToRoomsButton"));
    serverBackToRoomsButton->setToolTip(
      QStringLiteral("Вернуться к списку чатов без отключения от сервера"));
    serverBackToRoomsButton->setVisible(false);
    outer->addWidget(serverBackToRoomsButton);
    connectButton = new QPushButton(QStringLiteral("Подключиться"), formPage);
    connectButton->setObjectName(QStringLiteral("connectButton"));
    serverLogoutButton = new QPushButton(QStringLiteral("Выйти из учётной записи"), formPage);
    serverLogoutButton->setObjectName(QStringLiteral("serverLogoutButton"));
    outer->addWidget(connectButton);
    outer->addWidget(serverLogoutButton);
    outer->addStretch(1);

    scroll->setWidget(formPage);

    QObject::connect(connectButton, &QPushButton::clicked, formPage, [this] {
      QVector<ChatServerEndpoint> extra;
      QString parseError;
      if (!parseEndpointsField(endpointsEdit->text(), &extra, &parseError)) {
        showInlineError(connectErrorLabel, parseError);
        return;
      }
      const QString tlsMode = tlsModeCombo->currentData().toString();
      QString err;
      if (!controller->connectWithParams(serverHostEdit->text(),
          static_cast<quint16>(serverPortSpin->value()), extra,
          roomPasswordEdit->text(), tlsMode, caCertEdit->text(),
          pinEdit->text(), expectedPeerEdit->text(), &err)) {
        showInlineError(connectErrorLabel, err);
      } else {
        showInlineError(connectErrorLabel, QString());
      }
    });
    QObject::connect(serverBackToRoomsButton, &QPushButton::clicked, formPage, [this] {
      controller->backToRoomList();
    });
    QObject::connect(serverLogoutButton, &QPushButton::clicked, formPage, [this] {
      controller->logout();
    });
    return scroll;
  }

  QWidget* buildRoomListPage(QWidget* parent) {
    auto* page = new QWidget(parent);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(6);

    auto* header = new QHBoxLayout();
    auto* headerLabel = new QLabel(QStringLiteral("Чаты комнаты"), page);
    headerLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    headerLabel->setMinimumWidth(0);
    auto* refreshBtn = new QPushButton(QStringLiteral("Обновить"), page);
    refreshBtn->setObjectName(QStringLiteral("refreshRoomsButton"));
    auto* serverBtn = new QPushButton(QStringLiteral("Сервер…"), page);
    serverBtn->setObjectName(QStringLiteral("serverSettingsButton"));
    header->addWidget(headerLabel, 1);
    header->addWidget(refreshBtn);
    header->addWidget(serverBtn);
    layout->addLayout(header);

    roomListWidget = new QListWidget(page);
    roomListWidget->setObjectName(QStringLiteral("roomListWidget"));
    roomListWidget->setMinimumWidth(0);
    roomListWidget->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    layout->addWidget(roomListWidget, 1);

    auto* bottom = new QHBoxLayout();
    auto* openBtn = new QPushButton(QStringLiteral("Открыть чат"), page);
    openBtn->setObjectName(QStringLiteral("openRoomButton"));
    auto* logoutBtn = new QPushButton(QStringLiteral("Выйти"), page);
    logoutBtn->setObjectName(QStringLiteral("roomListLogoutButton"));
    bottom->addWidget(openBtn, 1);
    bottom->addWidget(logoutBtn);
    layout->addLayout(bottom);

    QObject::connect(refreshBtn, &QPushButton::clicked, page, [this] {
      controller->refreshRoomList();
    });
    QObject::connect(serverBtn, &QPushButton::clicked, page, [this] {
      controller->showServerSettings();
    });
    QObject::connect(openBtn, &QPushButton::clicked, page, [this] {
      openSelectedRoom();
    });
    QObject::connect(logoutBtn, &QPushButton::clicked, page, [this] {
      controller->logout();
    });
    QObject::connect(roomListWidget, &QListWidget::itemDoubleClicked, page,
      [this](QListWidgetItem* item) {
        if (item) {
          controller->openRoom(item->data(Qt::UserRole).toString());
        }
      });
    return page;
  }

  QWidget* buildRoomPage(QWidget* parent) {
    auto* page = new QWidget(parent);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(4);

    auto* topBar = new QHBoxLayout();
    topBar->setSpacing(6);
    backButton = new QPushButton(QStringLiteral("← Чаты"), page);
    backButton->setObjectName(QStringLiteral("backToRoomListButton"));
    roomTitleLabel = new QLabel(page);
    roomTitleLabel->setObjectName(QStringLiteral("roomTitleLabel"));
    roomTitleLabel->setTextFormat(Qt::PlainText);
    roomTitleLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    roomTitleLabel->setMinimumWidth(0);
    roomOutboxLabel = new QLabel(page);
    roomOutboxLabel->setObjectName(QStringLiteral("roomOutboxLabel"));
    roomOutboxLabel->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    topBar->addWidget(backButton);
    topBar->addWidget(roomTitleLabel, 1);
    topBar->addWidget(roomOutboxLabel);
    layout->addLayout(topBar);

    roomSendErrorLabel = makeInlineErrorLabel(page);
    roomSendErrorLabel->setObjectName(QStringLiteral("roomSendErrorLabel"));
    layout->addWidget(roomSendErrorLabel);

    chat = new ChatWidget(page);
    chat->setObjectName(QStringLiteral("roomChatWidget"));
    chat->setFeatures(ChatFeatures::textOnlyMvp());
    chat->setMinimumHeight(0);
    chat->setMinimumWidth(0);
    chat->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    chat->setModel(controller->chatModel());
    chat->setOwnAuthor(controller->ownAuthorSubject());
    chat->inputWidget()->setPlaceholderText(QStringLiteral("Сообщение…"));
    chat->inputWidget()->setLinesPerHeight(1, 4);
    layout->addWidget(chat, 1);

    QObject::connect(backButton, &QPushButton::clicked, page, [this] {
      controller->backToRoomList();
    });
    QObject::connect(chat, &ChatWidget::messageSubmitted, page,
      [this](const QString& text) {
        QString err;
        if (controller->sendCurrentText(text, &err)) {
          chat->clearInput();
          showInlineError(roomSendErrorLabel, QString());
        } else {
          showInlineError(roomSendErrorLabel, err);
        }
      });
    return page;
  }
};

MobileChatWidget::MobileChatWidget(ChatClientUiController* controller,
  QWidget* parent)
  : QWidget(parent)
  , d(std::make_unique<Private>()) {
  d->controller = controller;
  setObjectName(QStringLiteral("MobileChatWidget"));
  setMinimumSize(0, 0);

  setStyleSheet(QStringLiteral(
    "QPushButton { min-height: 36px; padding: 6px 12px; }"
    "QLineEdit, QSpinBox, QComboBox { min-height: 34px; }"
    "QListWidget::item { min-height: 40px; }"));

  auto* rootLayout = new QVBoxLayout(this);
  rootLayout->setContentsMargins(6, 6, 6, 6);
  rootLayout->setSpacing(4);

  d->stack = new QStackedWidget(this);
  d->stack->setObjectName(QStringLiteral("mobileChatStack"));
  d->stack->addWidget(d->buildLoginPage(d->stack));
  d->stack->addWidget(d->buildServerPage(d->stack));
  d->stack->addWidget(d->buildRoomListPage(d->stack));
  d->stack->addWidget(d->buildRoomPage(d->stack));
  rootLayout->addWidget(d->stack, 1);

  // Полный журнал живёт в отдельном немодальном окне (на Android закрывается
  // штатной кнопкой «Назад»), на основном экране остаются только строки статуса.
  d->logDialog = new QDialog(this);
  d->logDialog->setObjectName(QStringLiteral("connectionLogDialog"));
  d->logDialog->setWindowTitle(QStringLiteral("Журнал подключения"));
  d->logDialog->setModal(false);
  d->logDialog->resize(560, 640);
  auto* logDialogLayout = new QVBoxLayout(d->logDialog);
  logDialogLayout->setContentsMargins(0, 0, 0, 0);
  logDialogLayout->setSpacing(0);

  d->connectionLogView = new QPlainTextEdit(d->logDialog);
  d->connectionLogView->setObjectName(QStringLiteral("connectionLogView"));
  d->connectionLogView->setReadOnly(true);
  d->connectionLogView->setMinimumWidth(0);
  d->connectionLogView->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  d->connectionLogView->document()->setMaximumBlockCount(500);
  d->connectionLogView->setPlaceholderText(QStringLiteral(
    "Здесь будут записи о подключении, проверке TLS и доставке сообщений."));
  logDialogLayout->addWidget(d->connectionLogView);

  const QString logFilePath = ChatClientUiController::defaultSessionLogFilePath();
  d->logFilePathLabel = new QLabel(
    QStringLiteral("Файл лога: ") + logFilePath, d->logDialog);
  d->logFilePathLabel->setObjectName(QStringLiteral("logFilePathLabel"));
  d->logFilePathLabel->setVisible(false);
  d->logDialog->setToolTip(
    QStringLiteral("Журнал подключения. Файл лога: %1").arg(logFilePath));

  d->insecureBanner = new QLabel(this);
  d->insecureBanner->setObjectName(QStringLiteral("insecureBanner"));
  d->insecureBanner->setWordWrap(true);
  d->insecureBanner->setText(QStringLiteral(
    "ВНИМАНИЕ: небезопасное соединение (без TLS или без проверки сертификата). Только для теста в доверенной LAN."));
  d->insecureBanner->setVisible(false);
  rootLayout->addWidget(d->insecureBanner);

  d->lobbyStatusLabel = new QLabel(this);
  d->lobbyStatusLabel->setObjectName(QStringLiteral("lobbyStatusLabel"));
  d->lobbyStatusLabel->setWordWrap(true);
  d->lobbyStatusLabel->setStyleSheet(QStringLiteral(
    "color: #8a5a00; font-weight: bold;"));
  d->lobbyStatusLabel->setText(QStringLiteral(
    "Вы в гостевой комнате: доступ к сервисным чатам откроется после одобрения администратором или модератором сервера."));
  d->lobbyStatusLabel->setVisible(false);
  rootLayout->addWidget(d->lobbyStatusLabel);

  d->historyGapLabel = new QLabel(this);
  d->historyGapLabel->setObjectName(QStringLiteral("historyGapLabel"));
  d->historyGapLabel->setWordWrap(true);
  d->historyGapLabel->setVisible(false);
  rootLayout->addWidget(d->historyGapLabel);

  d->errorStatusLabel = new QLabel(this);
  d->errorStatusLabel->setObjectName(QStringLiteral("errorStatusLabel"));
  d->errorStatusLabel->setWordWrap(true);
  d->errorStatusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  d->errorStatusLabel->setMinimumWidth(0);
  d->errorStatusLabel->setVisible(false);
  rootLayout->addWidget(d->errorStatusLabel);

  d->statusLabel = new QLabel(this);
  d->statusLabel->setObjectName(QStringLiteral("sessionStatusLabel"));
  d->statusLabel->setWordWrap(true);
  d->statusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  d->statusLabel->setMinimumWidth(0);
  auto* statusRow = new QHBoxLayout();
  statusRow->setContentsMargins(0, 0, 0, 0);
  statusRow->setSpacing(6);
  statusRow->addWidget(d->statusLabel, 1);
  d->openLogButton = new QPushButton(QStringLiteral("Лог"), this);
  d->openLogButton->setObjectName(QStringLiteral("openLogButton"));
  d->openLogButton->setAccessibleName(QStringLiteral("Лог"));
  d->openLogButton->setToolTip(
    QStringLiteral("Открыть полный журнал подключения в отдельном окне"));
  d->openLogButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
  d->openLogButton->setStyleSheet(QStringLiteral(
    "QPushButton { min-height: 24px; max-height: 28px; padding: 2px 10px; }"));
  statusRow->addWidget(d->openLogButton, 0, Qt::AlignVCenter);
  rootLayout->addLayout(statusRow);

  d->outboxStatusLabel = new QLabel(this);
  d->outboxStatusLabel->setObjectName(QStringLiteral("outboxStatusLabel"));
  d->outboxStatusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  d->outboxStatusLabel->setMinimumWidth(0);
  rootLayout->addWidget(d->outboxStatusLabel);

  connect(d->controller, &ChatClientUiController::pageChanged, this,
    [this](int pageIndex) { d->onPageChanged(pageIndex); });
  connect(d->controller, &ChatClientUiController::roomsChanged, this,
    [this] { d->populateRooms(); });
  connect(d->controller, &ChatClientUiController::statusChanged, this,
    [this] { d->refreshStatus(); });
  connect(d->controller, &ChatClientUiController::configChanged, this,
    [this] { d->refreshStatus(); });
  connect(d->controller, &ChatClientUiController::seedBackupReady, this,
    [this](const QStringList& words) {
      d->seedWordsLabel->setText(words.join(QLatin1Char(' ')));
      d->stack->setCurrentIndex(0);
      d->seedBox->setVisible(true);
    });
  connect(d->controller, &ChatClientUiController::errorOccurred, this,
    [this](const QString& message) {
      d->errorStatusLabel->setText(briefErrorLine(message));
      d->errorStatusLabel->setToolTip(message);
      d->errorStatusLabel->setVisible(true);
    });
  connect(d->controller, &ChatClientUiController::logAppended, this,
    [this](const QString& message) {
      if (!d->connectionLogView) {
        return;
      }
      d->connectionLogView->appendPlainText(QStringLiteral("[%1] %2")
        .arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss")), message));
      d->connectionLogView->moveCursor(QTextCursor::End);
    });
  connect(d->openLogButton, &QPushButton::clicked, this,
    &MobileChatWidget::openLogDialog);

  d->stack->setCurrentIndex(d->controller->currentPageIndex());
  d->populateServerFields();
  d->populateRooms();
  d->refreshStatus();
}

MobileChatWidget::~MobileChatWidget() = default;

QStackedWidget* MobileChatWidget::stackWidget() const {
  return d->stack;
}

ChatWidget* MobileChatWidget::chatWidget() const {
  return d->chat;
}

QWidget* MobileChatWidget::pageWidget(int index) const {
  return d->stack->widget(index);
}

QLabel* MobileChatWidget::statusLabel() const {
  return d->statusLabel;
}

QLabel* MobileChatWidget::outboxStatusLabel() const {
  return d->outboxStatusLabel;
}

QLabel* MobileChatWidget::errorStatusLabel() const {
  return d->errorStatusLabel;
}

QLabel* MobileChatWidget::historyGapLabel() const {
  return d->historyGapLabel;
}

QLabel* MobileChatWidget::insecureBanner() const {
  return d->insecureBanner;
}

QWidget* MobileChatWidget::seedBackupBox() const {
  return d->seedBox;
}

QLabel* MobileChatWidget::seedWordsLabel() const {
  return d->seedWordsLabel;
}

QPushButton* MobileChatWidget::seedBackupContinueButton() const {
  return d->seedContinueButton;
}

QPushButton* MobileChatWidget::backToRoomListButton() const {
  return d->backButton;
}

QListWidget* MobileChatWidget::roomListWidget() const {
  return d->roomListWidget;
}

QLabel* MobileChatWidget::roomTitleLabel() const {
  return d->roomTitleLabel;
}

QLabel* MobileChatWidget::roomOutboxLabel() const {
  return d->roomOutboxLabel;
}

QLabel* MobileChatWidget::roomSendErrorLabel() const {
  return d->roomSendErrorLabel;
}

QLineEdit* MobileChatWidget::serverHostEdit() const {
  return d->serverHostEdit;
}

QSpinBox* MobileChatWidget::serverPortSpin() const {
  return d->serverPortSpin;
}

QComboBox* MobileChatWidget::tlsModeCombo() const {
  return d->tlsModeCombo;
}

QLineEdit* MobileChatWidget::roomPasswordEdit() const {
  return d->roomPasswordEdit;
}

QPushButton* MobileChatWidget::connectButton() const {
  return d->connectButton;
}

QPushButton* MobileChatWidget::serverBackToRoomsButton() const {
  return d->serverBackToRoomsButton;
}

QPlainTextEdit* MobileChatWidget::connectionLogView() const {
  return d->connectionLogView;
}

QLabel* MobileChatWidget::logFilePathLabel() const {
  return d->logFilePathLabel;
}

QPushButton* MobileChatWidget::openLogButton() const {
  return d->openLogButton;
}

void MobileChatWidget::openLogDialog() {
  if (!d->logDialog) {
    return;
  }
  if (!d->logDialog->isVisible()) {
    // Компактный размер по умолчанию для настольного окна; на Android окно
    // диалога разворачивает системная оболочка.
    d->logDialog->resize(560, 640);
  }
  d->logDialog->show();
  d->logDialog->raise();
  d->logDialog->activateWindow();
  if (d->connectionLogView) {
    d->connectionLogView->moveCursor(QTextCursor::End);
  }
}
