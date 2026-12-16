CREATE TABLE IF NOT EXISTS collab_chat (
    id TEXT PRIMARY KEY,
    service_id TEXT NOT NULL,
    author TEXT NOT NULL DEFAULT '',
    author_name TEXT NOT NULL DEFAULT '',
    text TEXT NOT NULL,
    created_at INTEGER NOT NULL DEFAULT 0
);

CREATE INDEX IF NOT EXISTS idx_collab_chat_service
    ON collab_chat(service_id, created_at);
