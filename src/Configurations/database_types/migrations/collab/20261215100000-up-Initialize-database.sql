-- Сетевой режим узла и известные пиры. Значения по умолчанию также хранятся
-- в системных параметрах профиля; таблица — задел для сохранения состояния.
CREATE TABLE IF NOT EXISTS "collab_network" (
	"id" INTEGER PRIMARY KEY CHECK ("id" = 1),
	"enabled" INTEGER NOT NULL DEFAULT 0,
	"listen_port" INTEGER NOT NULL DEFAULT 0,
	"discovery" INTEGER NOT NULL DEFAULT 1,
	"display_name" TEXT NOT NULL DEFAULT '',
	"instance_id" TEXT NOT NULL DEFAULT ''
);

-- Сервисы узла: описание, владелец, ревизии и полномочия.
CREATE TABLE IF NOT EXISTS "collab_services" (
	"id" TEXT PRIMARY KEY,
	"name" TEXT NOT NULL DEFAULT '',
	"kind" TEXT NOT NULL DEFAULT 'document-room',
	"enabled" INTEGER NOT NULL DEFAULT 0,
	"port_mode" TEXT NOT NULL DEFAULT 'inherit',
	"port" INTEGER NOT NULL DEFAULT 0,
	"visibility" TEXT NOT NULL DEFAULT 'listed',
	"owner" TEXT NOT NULL DEFAULT '',
	"policy_revision" INTEGER NOT NULL DEFAULT 0,
	"authority_epoch" INTEGER NOT NULL DEFAULT 0,
	"authority_owner" TEXT NOT NULL DEFAULT '',
	"revision" INTEGER NOT NULL DEFAULT 1,
	"updated_at" INTEGER NOT NULL DEFAULT 0
);

-- Документы, опубликованные сервисом.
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

-- Заместители сервиса в порядке приоритета.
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

-- Политика доступа: субъект, область, ключ и значение JSON.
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

-- Известные узлы и их последние адреса.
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

-- Локальные псевдонимы пользователей (только этот профиль).
CREATE TABLE IF NOT EXISTS "collab_aliases" (
	"subject" TEXT PRIMARY KEY,
	"alias" TEXT NOT NULL,
	"updated_at" INTEGER NOT NULL DEFAULT 0
);
