CREATE TABLE IF NOT EXISTS collab_invites (
    jti TEXT PRIMARY KEY,
    service_id TEXT NOT NULL,
    role TEXT NOT NULL,
    issuer TEXT NOT NULL DEFAULT '',
    issued_at INTEGER NOT NULL DEFAULT 0,
    expires_at INTEGER NOT NULL DEFAULT 0,
    max_uses INTEGER NOT NULL DEFAULT 1,
    uses INTEGER NOT NULL DEFAULT 0,
    revoked INTEGER NOT NULL DEFAULT 0
);

CREATE INDEX IF NOT EXISTS idx_collab_invites_service
    ON collab_invites(service_id);
