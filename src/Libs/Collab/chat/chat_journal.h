#pragma once
#include "Libs/Collab/chat/chat_message.h"
#include "Libs/Replica/replica/replica_engine.h"

#include <QHash>
#include <memory>
#include <optional>

class JournalStrategy;

/// Журнал чата поверх общего ReplicaEngine.
///
/// Каждое изменение состояния сообщения — новая append-only операция `message`
/// со своим id операции и полем `messageId` в payload. Текущее состояние
/// сообщения выбирается по версии автора и приоритету источника: авторское
/// состояние всегда сильнее снимка/копии из чужой базы. Удаление хранится как
/// tombstone (`deleted = true`), но `history()` его не возвращает.
class ChatJournal {
public:
  ChatJournal(QString streamId, QString actor,
    std::unique_ptr<IOperationStore> operations,
    std::unique_ptr<ISnapshotStore> snapshots);
  ~ChatJournal();

  bool load(QString* error = nullptr);
  bool append(const ChatMessage& message, QString* error = nullptr);
  bool receive(const ChatMessage& message, QString* error = nullptr);
  /// Применить сетевое состояние с явным указанием, подтверждено ли оно автором.
  bool receiveState(const ChatMessage& message, bool fromAuthor, bool sync,
    bool* changed, QString* error = nullptr);
  /// Редактирование своего сообщения локальным автором журнала.
  bool edit(const ChatMessage& updated, QString* error = nullptr);
  /// Удаление своего сообщения локальным автором журнала (tombstone).
  bool remove(const QString& messageId, QString* error = nullptr);

  /// Текущее состояние, включая tombstone удалённого сообщения.
  std::optional<ChatMessage> message(const QString& messageId) const;
  /// Видимые (не удалённые) сообщения от новых к старым.
  QVector<ChatMessage> history(int limit = 100) const;
  /// Снимок для синхронизации от старых к новым: последние `limit` видимых
  /// сообщений плюс все tombstone удалений.
  QVector<ChatMessage> syncHistory(int limit = 500) const;
  /// Все состояния конкретного автора (включая tombstone) от старых к новым.
  QVector<ChatMessage> authorStates(const QString& author) const;
  QVector<ReplicaOp> pendingOperations() const;

private:
  struct Record {
    ChatMessage message;
    int rank = 1;
    qint64 order = 0;
  };

  enum Rank {
    LocalDbRank = 1,
    ReplicaRank = 2,
    AuthorRank = 3,
    OwnLocalRank = 4,
  };

  static ReplicaOp toOperation(const ChatMessage& message);
  static ChatMessage toMessage(const ReplicaOp& op);
  static bool sameContent(const ChatMessage& left, const ChatMessage& right);
  static bool lessRecord(const Record& left, const Record& right);
  bool applyRecord(const ChatMessage& state, int rank, bool live,
    bool* changed, QString* error);
  bool persistNewState(const ChatMessage& state, int rank, bool remote,
    bool* changed, QString* error);

  std::unique_ptr<ReplicaEngine> engine;
  JournalStrategy* journal = nullptr;
  QString actorId;
  QHash<QString, Record> records;
  qint64 nextOrder = 0;
};
