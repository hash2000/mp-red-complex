CREATE TABLE IF NOT EXISTS collab_roles (
    service_id TEXT NOT NULL,
    subject TEXT NOT NULL,
    role TEXT NOT NULL,
    granted_by TEXT NOT NULL DEFAULT '',
    granted_at INTEGER NOT NULL DEFAULT 0,
    PRIMARY KEY (service_id, subject)
);

CREATE INDEX IF NOT EXISTS idx_collab_roles_service
    ON collab_roles(service_id);
