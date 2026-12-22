CREATE TABLE IF NOT EXISTS "chat_messages" (
	"id" TEXT PRIMARY KEY,
	"service_id" TEXT NOT NULL DEFAULT '',
	"author" TEXT NOT NULL DEFAULT '',
	"author_name" TEXT NOT NULL DEFAULT '',
	"text" TEXT NOT NULL,
	"created_at" INTEGER NOT NULL DEFAULT 0
);

CREATE INDEX IF NOT EXISTS idx_chat_messages_created
	ON chat_messages(created_at);

CREATE TABLE IF NOT EXISTS "collab_replica_ops" (
	"op_id" TEXT PRIMARY KEY,
	"stream_id" TEXT NOT NULL,
	"actor" TEXT NOT NULL DEFAULT '',
	"actor_seq" INTEGER NOT NULL DEFAULT 0,
	"server_seq" INTEGER NOT NULL DEFAULT 0,
	"clock" INTEGER NOT NULL DEFAULT 0,
	"type" TEXT NOT NULL,
	"payload" TEXT NOT NULL DEFAULT '{}',
	"created_at" INTEGER NOT NULL DEFAULT 0
);

CREATE INDEX IF NOT EXISTS idx_collab_replica_ops_stream
	ON collab_replica_ops(stream_id, server_seq);

CREATE TABLE IF NOT EXISTS "collab_replica_snapshots" (
	"stream_id" TEXT PRIMARY KEY,
	"revision" INTEGER NOT NULL DEFAULT 0,
	"payload" TEXT NOT NULL DEFAULT '{}',
	"created_at" INTEGER NOT NULL DEFAULT 0
);
