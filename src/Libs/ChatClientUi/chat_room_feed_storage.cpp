#include "chat_room_feed_storage.h"

#include "Libs/ChatWidgets/collab_chat_message.h"

#include <QVariant>

ChatRoomFeedStorage::ChatRoomFeedStorage(Loader loader, const QString& roomId)
  : currentRoomId(roomId)
  , loader(std::move(loader)) {
}

void ChatRoomFeedStorage::setLoader(Loader loaderFunc) {
  loader = std::move(loaderFunc);
}

void ChatRoomFeedStorage::setRoomId(const QString& roomId) {
  currentRoomId = roomId;
}

QString ChatRoomFeedStorage::roomId() const {
  return currentRoomId;
}

void ChatRoomFeedStorage::setOwnAuthor(const QString& ownAuthor) {
  ownAuthorValue = ownAuthor;
}

QString ChatRoomFeedStorage::ownAuthor() const {
  return ownAuthorValue;
}

QString ChatRoomFeedStorage::historyId() const {
  return currentRoomId;
}

QVector<Feed::Entry> ChatRoomFeedStorage::load(const Feed::Request& request) {
  const QVector<ChatDisplayMessage> items = loader
    ? loader(currentRoomId) : QVector<ChatDisplayMessage>();
  lastCount = items.size();

  QVector<Feed::Entry> all;
  all.reserve(items.size());
  for (int i = 0; i < items.size(); ++i) {
    const ChatDisplayMessage& item = items.at(i);
    Feed::Entry entry;
    entry.id = item.message.id;
    entry.sequence = static_cast<qint64>(i) + 1;
    entry.widthRatio = 1.0;

    CollabChatMessage data;
    data.id = item.message.id;
    data.author = item.message.author;
    data.authorName = item.message.authorName;
    data.text = item.message.text;
    data.timestampMs = item.message.timestampMs;
    data.color = item.message.color;
    data.own = (!ownAuthorValue.isEmpty() && item.message.author == ownAuthorValue)
      || item.pending;
    data.attachments = item.message.attachments;

    entry.data = QVariant::fromValue(data);
    all.append(entry);
  }

  const int limit = request.limit > 0 ? request.limit : all.size();
  if (request.direction == Feed::Direction::Older) {
    int end = all.size();
    if (request.anchorSequence > 0) {
      end = 0;
      while (end < all.size() && all.at(end).sequence < request.anchorSequence) {
        ++end;
      }
    }
    const int start = qMax(0, end - limit);
    return all.mid(start, end - start);
  }

  int start = 0;
  while (start < all.size() && all.at(start).sequence <= request.anchorSequence) {
    ++start;
  }
  return all.mid(start, qMin(limit, all.size() - start));
}

std::optional<int> ChatRoomFeedStorage::totalCount() const {
  return lastCount;
}
