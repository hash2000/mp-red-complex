#pragma once
#include "Libs/Collab/chat/chat_message.h"
#include "Libs/Replica/replica/replica_engine.h"

#include <memory>

class JournalStrategy;

/// Журнал чата поверх общего ReplicaEngine.
///
/// Сообщения хранятся как append-only операции, а `collab_chat` остаётся
/// проекцией для старого UI и совместимости.
class ChatJournal {
public:
	ChatJournal(QString streamId, QString actor,
		std::unique_ptr<IOperationStore> operations,
		std::unique_ptr<ISnapshotStore> snapshots);
	~ChatJournal();

	bool load(QString* error = nullptr);
	bool append(const ChatMessage& message, QString* error = nullptr);
	bool receive(const ChatMessage& message, QString* error = nullptr);
	QVector<ChatMessage> history(int limit = 100) const;
	QVector<ReplicaOp> pendingOperations() const;

private:
	static ReplicaOp toOperation(const ChatMessage& message);
	static ChatMessage toMessage(const ReplicaOp& op);

	std::unique_ptr<ReplicaEngine> engine;
	JournalStrategy* journal = nullptr;
};
