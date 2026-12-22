-- Единая схема кооперативного режима. Релиз с Collab ещё не выходил,
-- поэтому история миграций сведена к одной начальной миграции.

CREATE TABLE IF NOT EXISTS "collab_network" (
	"id" INTEGER PRIMARY KEY CHECK ("id" = 1),
	"enabled" INTEGER NOT NULL DEFAULT 0,
	"listen_port" INTEGER NOT NULL DEFAULT 0,
	"discovery" INTEGER NOT NULL DEFAULT 1,
	"display_name" TEXT NOT NULL DEFAULT '',
	"instance_id" TEXT NOT NULL DEFAULT ''
);

CREATE TABLE IF NOT EXISTS "collab_services" (
	"id" TEXT PRIMARY KEY,
	"name" TEXT NOT NULL DEFAULT '',
	"kind" TEXT NOT NULL DEFAULT 'document-room',
	"enabled" INTEGER NOT NULL DEFAULT 0,
	"port_mode" TEXT NOT NULL DEFAULT 'inherit',
	"port" INTEGER NOT NULL DEFAULT 0,
	"visibility" TEXT NOT NULL DEFAULT 'listed',
	"visible_in_lobby" INTEGER NOT NULL DEFAULT 1,
	"trust_mode" TEXT NOT NULL DEFAULT 'guest-room',
	"max_participants" INTEGER NOT NULL DEFAULT 16,
	"owner" TEXT NOT NULL DEFAULT '',
	"policy_revision" INTEGER NOT NULL DEFAULT 0,
	"authority_epoch" INTEGER NOT NULL DEFAULT 0,
	"authority_owner" TEXT NOT NULL DEFAULT '',
	"revision" INTEGER NOT NULL DEFAULT 1,
	"updated_at" INTEGER NOT NULL DEFAULT 0
);

CREATE TABLE IF NOT EXISTS "collab_service_documents" (
	"service_id" TEXT NOT NULL,
	"document_id" TEXT NOT NULL,
	"class" TEXT NOT NULL,
	"title" TEXT NOT NULL DEFAULT '',
	"storage_kind" TEXT NOT NULL,
	"storage_ref" TEXT NOT NULL,
	PRIMARY KEY ("service_id", "document_id"),
	FOREIGN KEY ("service_id") REFERENCES "collab_services" ("id") ON DELETE CASCADE
);

CREATE TABLE IF NOT EXISTS "collab_deputies" (
	"service_id" TEXT NOT NULL,
	"user_hash" TEXT NOT NULL,
	"priority" INTEGER NOT NULL DEFAULT 0,
	"mode" TEXT NOT NULL DEFAULT 'hot',
	"accepted" INTEGER NOT NULL DEFAULT 0,
	"updated_at" INTEGER NOT NULL DEFAULT 0,
	PRIMARY KEY ("service_id", "user_hash"),
	FOREIGN KEY ("service_id") REFERENCES "collab_services" ("id") ON DELETE CASCADE
);

CREATE TABLE IF NOT EXISTS "collab_access" (
	"service_id" TEXT NOT NULL,
	"subject" TEXT NOT NULL,
	"scope" TEXT NOT NULL,
	"key" TEXT NOT NULL,
	"value" TEXT NOT NULL,
	"updated_at" INTEGER NOT NULL DEFAULT 0,
	PRIMARY KEY ("service_id", "subject", "scope", "key"),
	FOREIGN KEY ("service_id") REFERENCES "collab_services" ("id") ON DELETE CASCADE
);

CREATE TABLE IF NOT EXISTS "collab_peers" (
	"peer_id" TEXT NOT NULL,
	"instance_id" TEXT NOT NULL DEFAULT '',
	"user_hash" TEXT NOT NULL DEFAULT '',
	"display_name" TEXT NOT NULL DEFAULT '',
	"address" TEXT NOT NULL DEFAULT '',
	"port" INTEGER NOT NULL DEFAULT 0,
	"last_seen" INTEGER NOT NULL DEFAULT 0,
	"trust" TEXT NOT NULL DEFAULT 'unknown',
	PRIMARY KEY ("peer_id", "instance_id")
);

CREATE TABLE IF NOT EXISTS "collab_aliases" (
	"subject" TEXT PRIMARY KEY,
	"alias" TEXT NOT NULL,
	"updated_at" INTEGER NOT NULL DEFAULT 0
);

CREATE TABLE IF NOT EXISTS "collab_roles" (
	"service_id" TEXT NOT NULL,
	"subject" TEXT NOT NULL,
	"role" TEXT NOT NULL,
	"granted_by" TEXT NOT NULL DEFAULT '',
	"granted_at" INTEGER NOT NULL DEFAULT 0,
	PRIMARY KEY ("service_id", "subject")
);

CREATE INDEX IF NOT EXISTS idx_collab_roles_service
	ON collab_roles(service_id);

CREATE TABLE IF NOT EXISTS "collab_audit" (
	"id" INTEGER PRIMARY KEY AUTOINCREMENT,
	"service_id" TEXT NOT NULL,
	"actor" TEXT NOT NULL DEFAULT '',
	"action" TEXT NOT NULL,
	"target" TEXT NOT NULL DEFAULT '',
	"details" TEXT NOT NULL DEFAULT '',
	"created_at" INTEGER NOT NULL DEFAULT 0
);

CREATE INDEX IF NOT EXISTS idx_collab_audit_service
	ON collab_audit(service_id, id);

CREATE TABLE IF NOT EXISTS "collab_invites" (
	"jti" TEXT PRIMARY KEY,
	"service_id" TEXT NOT NULL,
	"role" TEXT NOT NULL,
	"issuer" TEXT NOT NULL DEFAULT '',
	"issued_at" INTEGER NOT NULL DEFAULT 0,
	"expires_at" INTEGER NOT NULL DEFAULT 0,
	"max_uses" INTEGER NOT NULL DEFAULT 1,
	"uses" INTEGER NOT NULL DEFAULT 0,
	"revoked" INTEGER NOT NULL DEFAULT 0
);

CREATE INDEX IF NOT EXISTS idx_collab_invites_service
	ON collab_invites(service_id);

CREATE TABLE IF NOT EXISTS "collab_peer_access" (
	"subject" TEXT PRIMARY KEY,
	"display_name" TEXT NOT NULL DEFAULT '',
	"decision" TEXT NOT NULL,
	"updated_at" INTEGER NOT NULL DEFAULT 0
);
