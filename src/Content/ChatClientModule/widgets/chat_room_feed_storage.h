#pragma once

#include "Content/ChatClientModule/session/chat_client_types.h"
#include "Libs/Feed/storage/feed_storage.h"

#include <QString>
#include <QVector>

#include <functional>
#include <optional>

/// Адаптер истории комнаты `ChatClientSession` к хранилищу ленты `Feed::IFeedStorage`.
///
/// Хранилище не владеет сессией: чтение сообщений выполняет переданный загрузчик,
/// а записи получают монотонные номера 1..N в порядке от старых к новым.
class ChatRoomFeedStorage : public Feed::IFeedStorage {
public:
  using Loader = std::function<QVector<ChatDisplayMessage>(const QString& roomId)>;

  ChatRoomFeedStorage() = default;
  explicit ChatRoomFeedStorage(Loader loader, const QString& roomId = QString());
  ~ChatRoomFeedStorage() override = default;

  void setLoader(Loader loader);
  void setRoomId(const QString& roomId);
  QString roomId() const;
  void setOwnAuthor(const QString& ownAuthor);
  QString ownAuthor() const;

  QString historyId() const override;
  QVector<Feed::Entry> load(const Feed::Request& request) override;
  std::optional<int> totalCount() const override;

private:
  QString currentRoomId;
  QString ownAuthorValue;
  Loader loader;
  std::optional<int> lastCount;
};
