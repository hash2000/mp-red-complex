#pragma once

#include "Content/ChatClientModule/session/chat_client_session.h"
#include "Content/ChatClientModule/session/chat_client_types.h"

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <memory>

namespace Feed {
class Model;
}

class UserAuthService;
class ChatRoomFeedStorage;

enum class ChatUiPage {
  Login = 0,
  ServerConnect = 1,
  RoomList = 2,
  Room = 3,
};

/// Зависимости UI-контроллера: пути профиля и базы, словарь BIP-39, фабрики
/// шлюза и хранилища сессии и путь файла QSettings (для изоляции тестов).
struct ChatClientUiDeps {
  QString authRootDir;
  QString storeDir;
  QString wordlistPath;
  std::shared_ptr<IChatScheduler> scheduler;
  ChatClientSession::GatewayFactory gatewayFactory;
  ChatClientSession::StoreFactory storeFactory;
  QString settingsFilePath;
};

/// Контроллер экранов мобильного/компактного клиента чата.
///
/// Связывает `UserAuthService`, `ChatClientSession` и модель ленты `Feed::Model`,
/// хранит в QSettings только несекретные параметры подключения, а пароль комнаты
/// держит исключительно в оперативной памяти на время работы приложения.
class ChatClientUiController : public QObject {
  Q_OBJECT

public:
  explicit ChatClientUiController(const ChatClientUiDeps& deps = ChatClientUiDeps{},
    QObject* parent = nullptr);
  ~ChatClientUiController() override;

  /// Путь к текстовому файлу диагностического лога приложения (без секретов).
  static QString defaultSessionLogFilePath();

  UserAuthService* auth() const;
  ChatClientSession* session() const;

  int currentPageIndex() const;
  ChatUiPage currentPage() const;
  ChatClientConfig clientConfig() const;
  QVector<ChatRoomInfo> rooms() const;
  Feed::Model* chatModel() const;
  ChatRoomFeedStorage* roomFeedStorage() const;

  bool isInsecureConnectionConfig() const;
  bool isInsecureSessionActiveOrConfigured() const;
  QString ownAuthorSubject() const;
  QString sessionStatusText() const;
  int pendingOutboxCount() const;
  QString lastErrorText() const;
  QString historyNotice() const;
  QString roomPasswordInMemory() const;
  QString activeRoomTitle() const;

  bool login(const QString& username, const QString& password,
    QString* error = nullptr);
  bool registerUser(const QString& username, const QString& password,
    const QString& displayName, QStringList* outSeedPhrase,
    QString* error = nullptr);
  bool importSeedPhrase(const QString& seedWords, const QString& password,
    const QString& username, QString* error = nullptr);
  void confirmSeedBackup();

  bool connectWithParams(const QString& host, quint16 port,
    const QVector<ChatServerEndpoint>& extraEndpoints,
    const QString& roomPassword, const QString& tlsMode,
    const QString& caCertificateFile, const QString& pinnedCertSha256Hex,
    const QString& expectedServerPeerIdHex, QString* error = nullptr);

  void refreshRoomList();
  void openRoom(const QString& serviceId);
  void backToRoomList();
  void showServerSettings();
  bool hasActiveConnection() const;
  bool sendCurrentText(const QString& text, QString* error = nullptr);
  void logout();

  void handleApplicationState(Qt::ApplicationState state);

signals:
  void pageChanged(int pageIndex);
  void roomsChanged();
  void statusChanged();
  void configChanged();
  void seedBackupReady(const QStringList& seedWords);
  void errorOccurred(const QString& message);
  void historyGapChanged();
  void logAppended(const QString& message);

private:
  class Private;
  std::unique_ptr<Private> d;
};
