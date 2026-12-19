CREATE TABLE IF NOT EXISTS collab_peer_access (
    subject TEXT PRIMARY KEY,
    display_name TEXT NOT NULL DEFAULT '',
    decision TEXT NOT NULL,
    updated_at INTEGER NOT NULL DEFAULT 0
);
