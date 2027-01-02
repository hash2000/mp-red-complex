#include "chat_client_types.h"
#include "chat_network_gateway.h"

QString chatSessionStateName(ChatSessionState state) {
  switch (state) {
  case ChatSessionState::LoggedOut:
    return QStringLiteral("LoggedOut");
  case ChatSessionState::Connecting:
    return QStringLiteral("Connecting");
  case ChatSessionState::Synchronizing:
    return QStringLiteral("Synchronizing");
  case ChatSessionState::Online:
    return QStringLiteral("Online");
  case ChatSessionState::Offline:
    return QStringLiteral("Offline");
  case ChatSessionState::Suspended:
    return QStringLiteral("Suspended");
  }
  return QStringLiteral("Offline");
}

QString chatSessionStateLabel(ChatSessionState state, int pendingOutboxCount) {
  switch (state) {
  case ChatSessionState::LoggedOut:
    return QStringLiteral("Требуется вход");
  case ChatSessionState::Connecting:
    return QStringLiteral("Подключение…");
  case ChatSessionState::Synchronizing:
    return QStringLiteral("Синхронизация истории…");
  case ChatSessionState::Online:
    return QStringLiteral("В сети");
  case ChatSessionState::Offline:
    return pendingOutboxCount > 0
      ? QStringLiteral("Offline — исходящие сохранены локально (%1)").arg(pendingOutboxCount)
      : QStringLiteral("Offline — нет соединения");
  case ChatSessionState::Suspended:
    return QStringLiteral("Приостановлено (приложение в фоне)");
  }
  return QStringLiteral("Offline — нет соединения");
}
