#include "Content/CollabModule/services/chat_journal.h"
#include "Libs/Replica/in_memory/in_memory_stores.h"
#include "Libs/Replica/journal/journal_strategy.h"

#include <QDateTime>
#include <QSet>

ChatJournal::ChatJournal(QString streamId, QString actor,
	std::unique_ptr<IOperationStore> operations,
	std::unique_ptr<ISnapshotStore> snapshots) {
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
	return engine && engine->load(error);
}

ReplicaOp ChatJournal::toOperation(const ChatMessage& message) {
	ReplicaOp op;
	op.id = message.id;
	op.streamId = QStringLiteral("chat:%1").arg(message.serviceId);
	op.actor = message.author;
	op.type = QStringLiteral("message");
	op.clock = static_cast<quint64>(message.timestampMs);
	op.payload = QJsonObject{
		{ QStringLiteral("author"), message.author },
		{ QStringLiteral("authorName"), message.authorName },
		{ QStringLiteral("service"), message.serviceId },
		{ QStringLiteral("text"), message.text },
		{ QStringLiteral("timestampMs"), message.timestampMs },
		{ QStringLiteral("color"), message.color },
	};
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
	message.id = op.id;
	message.serviceId = op.payload.value(QStringLiteral("service")).toString();
	message.storageId = message.serviceId;
	message.author = op.payload.value(QStringLiteral("author")).toString();
	message.authorName = op.payload.value(QStringLiteral("authorName")).toString();
	message.text = op.payload.value(QStringLiteral("text")).toString();
	message.timestampMs = op.payload.value(QStringLiteral("timestampMs")).toInteger();
	message.color = op.payload.value(QStringLiteral("color")).toInt(-1);
	if (op.payload.value(QStringLiteral("kind")).isString()) {
		message.kind = op.payload.value(QStringLiteral("kind")).toString();
	}
	if (op.payload.value(QStringLiteral("attachments")).isArray()) {
		message.attachments = op.payload.value(QStringLiteral("attachments")).toArray();
	}
	return message;
}

bool ChatJournal::append(const ChatMessage& message, QString* error) {
	return engine && engine->appendLocal(toOperation(message), error);
}

bool ChatJournal::receive(const ChatMessage& message, QString* error) {
	return engine && engine->receive(toOperation(message), error);
}

QVector<ChatMessage> ChatJournal::history(int limit) const {
	QVector<ChatMessage> result;
	if (!journal) {
		return result;
	}
	const auto entries = journal->entries();
	const int start = qMax(0, entries.size() - qMax(1, limit));
	QSet<QString> seen;
	for (int i = entries.size() - 1; i >= start; i--) {
		const ReplicaOp& op = entries.at(i);
		if (seen.contains(op.id)) {
			continue;
		}
		seen.insert(op.id);
		result.append(toMessage(op));
	}
	return result;
}

QVector<ReplicaOp> ChatJournal::pendingOperations() const {
	return engine ? engine->pendingOperations() : QVector<ReplicaOp>();
}
