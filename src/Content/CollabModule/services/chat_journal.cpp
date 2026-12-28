#include "Content/CollabModule/services/chat_journal.h"
#include "Libs/Replica/in_memory/in_memory_stores.h"
#include "Libs/Replica/journal/journal_strategy.h"

#include <QDateTime>
#include <QUuid>

#include <algorithm>
#include <utility>

namespace {

QString roomServiceId(const QString& streamId, const QString& fallback) {
  static const QString prefix = QStringLiteral("chat:");
  if (streamId.startsWith(prefix)) {
    return streamId.mid(prefix.size());
  }
  return streamId.isEmpty() ? fallback : streamId;
}

} // namespace

ChatJournal::ChatJournal(QString streamId, QString actor,
  std::unique_ptr<IOperationStore> operations,
  std::unique_ptr<ISnapshotStore> snapshots)
  : actorId(std::move(actor)) {
  auto strategy = std::make_unique<JournalStrategy>();
  journal = strategy.get();
  if (!operations) {
    operations = std::make_unique<InMemoryOperationStore>();
  }
  if (!snapshots) {
    snapshots = std::make_unique<InMemorySnapshotStore>();
  }
  engine = std::make_unique<ReplicaEngine>(std::move(streamId),
    std::move(actor), std::move(operations), std::move(snapshots),
    std::move(strategy), /*authoritative*/ true);
}

ChatJournal::~ChatJournal() = default;

bool ChatJournal::load(QString* error) {
  records.clear();
  nextOrder = 0;
  if (!engine || !engine->load(error)) {
    return false;
  }

  // При загрузке из локальной БД повторяем историю журнала по порядку записи:
  // более поздняя запись той же версии (например, лечащая операция) побеждает.
  const auto entries = journal->entries();
  for (int i = 0; i < entries.size(); ++i) {
    const ReplicaOp& op = entries.at(i);
    if (op.type != QLatin1String("message")) {
      continue;
    }
    ChatMessage state = toMessage(op);
    if (state.id.isEmpty() || state.author.isEmpty()) {
      continue;
    }
    state.fromAuthor = false;
    state.sync = false;
    auto existing = records.constFind(state.id);
    if (existing != records.constEnd()
      && state.version < existing.value().message.version) {
      continue;
    }
    Record record;
    record.message = std::move(state);
    record.rank = LocalDbRank;
    record.order = existing != records.constEnd()
      ? existing.value().order : nextOrder++;
    records.insert(record.message.id, record);
  }
  for (auto it = records.begin(); it != records.end(); ++it) {
    if (!actorId.isEmpty() && it.value().message.author == actorId) {
      it.value().rank = OwnLocalRank;
    }
  }
  return true;
}

ReplicaOp ChatJournal::toOperation(const ChatMessage& message) {
  ReplicaOp op;
  // id операции уникален для каждой записи журнала: редактирование и удаление
  // не должны отбрасываться дедупликацией ReplicaEngine по id исходного сообщения.
  op.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
  op.streamId = QStringLiteral("chat:%1").arg(message.serviceId);
  op.actor = message.author;
  op.type = QStringLiteral("message");
  op.clock = static_cast<quint64>(qMax<qint64>(0, message.timestampMs));
  op.payload = QJsonObject{
    { QStringLiteral("messageId"), message.id },
    { QStringLiteral("author"), message.author },
    { QStringLiteral("authorName"), message.authorName },
    { QStringLiteral("service"), message.serviceId },
    { QStringLiteral("text"), message.text },
    { QStringLiteral("timestampMs"), message.timestampMs },
    { QStringLiteral("color"), message.color },
    { QStringLiteral("version"), static_cast<qint64>(message.version) },
  };
  if (message.deleted) {
    op.payload.insert(QStringLiteral("deleted"), true);
  }
  if (message.kind != QLatin1String("text")) {
    op.payload.insert(QStringLiteral("kind"), message.kind);
  }
  if (!message.attachments.isEmpty()) {
    op.payload.insert(QStringLiteral("attachments"), message.attachments);
  }
  return op;
}

ChatMessage ChatJournal::toMessage(const ReplicaOp& op) {
  ChatMessage message;
  message.id = op.payload.value(QStringLiteral("messageId")).toString();
  if (message.id.isEmpty()) {
    message.id = op.id;
  }
  message.serviceId = op.payload.value(QStringLiteral("service")).toString();
  message.storageId = message.serviceId;
  message.author = op.payload.value(QStringLiteral("author")).toString();
  message.authorName = op.payload.value(QStringLiteral("authorName")).toString();
  message.text = op.payload.value(QStringLiteral("text")).toString();
  message.timestampMs = op.payload.value(QStringLiteral("timestampMs")).toInteger();
  message.color = op.payload.value(QStringLiteral("color")).toInt(-1);
  message.version = static_cast<quint64>(
    qMax<qint64>(1, op.payload.value(QStringLiteral("version")).toInteger(1)));
  message.deleted = op.payload.value(QStringLiteral("deleted")).toBool(false);
  if (message.deleted) {
    message.text.clear();
    message.kind = QStringLiteral("text");
    message.attachments = QJsonArray();
  }
  if (op.payload.value(QStringLiteral("kind")).isString() && !message.deleted) {
    message.kind = op.payload.value(QStringLiteral("kind")).toString();
  }
  if (op.payload.value(QStringLiteral("attachments")).isArray()
    && !message.deleted) {
    message.attachments = op.payload.value(QStringLiteral("attachments")).toArray();
  }
  return message;
}

bool ChatJournal::lessRecord(const Record& left, const Record& right) {
  if (left.message.timestampMs != right.message.timestampMs) {
    return left.message.timestampMs < right.message.timestampMs;
  }
  return left.order < right.order;
}

bool ChatJournal::sameContent(const ChatMessage& left,
  const ChatMessage& right) {
  return left.id == right.id
    && left.serviceId == right.serviceId
    && left.author == right.author
    && left.authorName == right.authorName
    && left.text == right.text
    && left.timestampMs == right.timestampMs
    && left.color == right.color
    && left.kind == right.kind
    && left.attachments == right.attachments
    && left.version == right.version
    && left.deleted == right.deleted;
}

bool ChatJournal::persistNewState(const ChatMessage& state, int rank,
  bool remote, bool* changed, QString* error) {
  ReplicaOp op = toOperation(state);
  if (remote) {
    if (!engine->receive(op, error)) {
      return false;
    }
  }
  else if (!engine->appendLocal(op, error)) {
    return false;
  }

  const auto existing = records.constFind(state.id);
  Record record;
  record.message = state;
  record.rank = rank;
  record.order = existing != records.constEnd() ? existing.value().order
    : nextOrder++;
  records.insert(state.id, record);
  if (changed) {
    *changed = true;
  }
  return true;
}

bool ChatJournal::applyRecord(const ChatMessage& input, int rank, bool live,
  bool* changed, QString* error) {
  if (changed) {
    *changed = false;
  }
  ChatMessage state = input;
  state.fromAuthor = false;
  state.sync = false;
  if (state.serviceId.isEmpty()) {
    state.serviceId = roomServiceId(engine->streamId(), state.serviceId);
  }
  state.storageId = state.serviceId;
  if (state.version == 0) {
    state.version = 1;
  }
  if (state.deleted) {
    state.text.clear();
    state.attachments = QJsonArray();
    state.kind = QStringLiteral("text");
  }

  if (state.id.isEmpty() || state.author.isEmpty() || state.serviceId.isEmpty()
    || (!state.deleted && (state.text.trimmed().isEmpty()
      || state.text.size() > ChatMessages::kMaxTextLength))) {
    if (error) {
      *error = QStringLiteral("Некорректное состояние сообщения чата.");
    }
    return false;
  }

  const auto existing = records.constFind(state.id);
  if (existing != records.constEnd()) {
    const Record& current = existing.value();
    if (current.message.author != state.author) {
      // Смена автора в записи возможна только как лечение непроверенной
      // локальной копии БД подтверждённым состоянием настоящего автора.
      const bool repairLocalDb = live && rank == AuthorRank
        && current.rank == LocalDbRank;
      if (!repairLocalDb) {
        if (error) {
          *error = QStringLiteral("Автор сообщения не совпадает.");
        }
        return false;
      }
    }

    bool accept = false;
    if (!live) {
      accept = state.version >= current.message.version;
    }
    else if (current.rank == OwnLocalRank) {
      // На узле самого автора его локальная копия и есть источник истины.
      accept = false;
    }
    else if (rank == AuthorRank) {
      accept = current.rank < AuthorRank
        || state.version >= current.message.version;
    }
    else {
      accept = current.rank < AuthorRank
        && (state.version > current.message.version
          || (state.version == current.message.version
            && current.rank < ReplicaRank));
    }

    if (!accept) {
      return true;
    }
    if (sameContent(current.message, state)) {
      if (live && rank > current.rank) {
        records[state.id].rank = rank;
      }
      return true;
    }
  }

  return persistNewState(state, rank, live, changed, error);
}

bool ChatJournal::append(const ChatMessage& message, QString* error) {
  ChatMessage state = message;
  state.deleted = false;
  state.version = 1;
  state.fromAuthor = false;
  state.sync = false;
  const int rank = (!actorId.isEmpty() && state.author == actorId)
    ? OwnLocalRank : AuthorRank;
  return applyRecord(state, rank, /*live=*/false, nullptr, error);
}

bool ChatJournal::receive(const ChatMessage& message, QString* error) {
  return receiveState(message, false, false, nullptr, error);
}

bool ChatJournal::receiveState(const ChatMessage& message, bool fromAuthor,
  bool sync, bool* changed, QString* error) {
  Q_UNUSED(sync);
  return applyRecord(message, fromAuthor ? AuthorRank : ReplicaRank,
    /*live=*/true, changed, error);
}

bool ChatJournal::edit(const ChatMessage& updated, QString* error) {
  const auto existing = records.constFind(updated.id);
  if (existing == records.constEnd() || existing.value().message.deleted) {
    if (error) {
      *error = QStringLiteral("Сообщение не найдено или уже удалено.");
    }
    return false;
  }
  if (existing.value().message.author != actorId || actorId.isEmpty()) {
    if (error) {
      *error = QStringLiteral("Нельзя редактировать чужое сообщение.");
    }
    return false;
  }
  const QString body = updated.text.trimmed();
  if (body.isEmpty() || body.size() > ChatMessages::kMaxTextLength) {
    if (error) {
      *error = QStringLiteral("Сообщение чата пустое или слишком длинное.");
    }
    return false;
  }

  ChatMessage state = existing.value().message;
  state.text = body;
  state.attachments = updated.attachments;
  state.kind = updated.kind.isEmpty() ? QStringLiteral("text") : updated.kind;
  if (state.attachments.isEmpty()) {
    state.kind = QStringLiteral("text");
  }
  state.version = existing.value().message.version + 1;
  state.deleted = false;
  return persistNewState(state, OwnLocalRank, false, nullptr, error);
}

bool ChatJournal::remove(const QString& messageId, QString* error) {
  const auto existing = records.constFind(messageId);
  if (existing == records.constEnd()) {
    if (error) {
      *error = QStringLiteral("Сообщение не найдено.");
    }
    return false;
  }
  if (existing.value().message.author != actorId || actorId.isEmpty()) {
    if (error) {
      *error = QStringLiteral("Нельзя удалить чужое сообщение.");
    }
    return false;
  }
  if (existing.value().message.deleted) {
    return true;
  }

  ChatMessage state = existing.value().message;
  state.text.clear();
  state.attachments = QJsonArray();
  state.kind = QStringLiteral("text");
  state.deleted = true;
  state.version = existing.value().message.version + 1;
  return persistNewState(state, OwnLocalRank, false, nullptr, error);
}

std::optional<ChatMessage> ChatJournal::message(const QString& messageId) const {
  const auto it = records.constFind(messageId);
  if (it == records.constEnd()) {
    return std::nullopt;
  }
  return it.value().message;
}

QVector<ChatMessage> ChatJournal::history(int limit) const {
  QVector<Record> visible;
  visible.reserve(records.size());
  for (auto it = records.constBegin(); it != records.constEnd(); ++it) {
    if (!it.value().message.deleted) {
      visible.append(it.value());
    }
  }
  std::sort(visible.begin(), visible.end(), lessRecord);

  QVector<ChatMessage> result;
  const int count = qMin(visible.size(), qMax(1, limit));
  result.reserve(count);
  for (int i = visible.size() - 1; i >= visible.size() - count; --i) {
    result.append(visible.at(i).message);
  }
  return result;
}

QVector<ChatMessage> ChatJournal::syncHistory(int limit) const {
  QVector<Record> active;
  QVector<Record> tombstones;
  for (auto it = records.constBegin(); it != records.constEnd(); ++it) {
    if (it.value().message.deleted) {
      tombstones.append(it.value());
    }
    else {
      active.append(it.value());
    }
  }
  std::sort(active.begin(), active.end(), lessRecord);
  if (active.size() > qMax(1, limit)) {
    active = active.mid(active.size() - qMax(1, limit));
  }
  active += tombstones;
  std::sort(active.begin(), active.end(), lessRecord);

  QVector<ChatMessage> result;
  result.reserve(active.size());
  for (const auto& record : active) {
    result.append(record.message);
  }
  return result;
}

QVector<ChatMessage> ChatJournal::authorStates(const QString& author) const {
  QVector<Record> own;
  for (auto it = records.constBegin(); it != records.constEnd(); ++it) {
    if (it.value().message.author == author) {
      own.append(it.value());
    }
  }
  std::sort(own.begin(), own.end(), lessRecord);

  QVector<ChatMessage> result;
  result.reserve(own.size());
  for (const auto& record : own) {
    result.append(record.message);
  }
  return result;
}

QVector<ReplicaOp> ChatJournal::pendingOperations() const {
  return engine ? engine->pendingOperations() : QVector<ReplicaOp>();
}
