#pragma once

#include "Libs/Collab/chat/chat_message.h"
#include "Libs/Collab/chat/chat_sync_messages.h"
#include "Libs/Identity/identity.h"
#include "Libs/Net/tcp/tcp_peer_transport.h"

#include <QByteArray>
#include <QString>
#include <QVector>

enum class ChatSessionState {
  LoggedOut,
  Connecting,
  Synchronizing,
  Online,
  Offline,
  Suspended,
};

QString chatSessionStateName(ChatSessionState state);
QString chatSessionStateLabel(ChatSessionState state, int pendingOutboxCount);

struct ChatServerEndpoint {
  QString host;
  quint16 port = 0;

  bool operator==(const ChatServerEndpoint&) const = default;
};

struct ChatRoomInfo {
  QString serviceId;
  QString title;
  QString documentId;
  bool enabled = true;
};

struct ChatClientConfig {
  QString serverHost;
  quint16 serverPort = 0;
  QVector<ChatServerEndpoint> endpoints;
  QString expectedServerPeerIdHex;
  QString roomPassword;
  QString initialServiceId;
  int pageLimit = ChatSyncMessages::kDefaultSyncPageLimit;
  TcpTlsOptions tlsOptions = [] {
    TcpTlsOptions options;
    options.mode = TcpTlsMode::TlsRequired;
    return options;
  }();
  int connectTimeoutMs = 5000;
  int handshakeTimeoutMs = 5000;
  int reconnectBaseDelayMs = 1000;
  int reconnectMaxDelayMs = 30000;
  double reconnectJitterRatio = 0.2;
  int joinTimeoutMs = 10000;
  int syncPageTimeoutMs = 15000;
  QString storeDir;
};

struct ChatClientIdentity {
  IdentityKeys keys;
  QString displayName;
  QByteArray storeKeyHex;
};

struct ChatDisplayMessage {
  ChatMessage message;
  bool pending = false;
  bool failed = false;
  QString pendingError;
};
