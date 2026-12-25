CREATE TABLE IF NOT EXISTS "packs" (
	"id" TEXT PRIMARY KEY,
	"name" TEXT NOT NULL UNIQUE,
	"title" TEXT NOT NULL DEFAULT '',
	"description" TEXT NOT NULL DEFAULT '',
	"author" TEXT NOT NULL DEFAULT '',
	"created_at" INTEGER NOT NULL DEFAULT 0,
	"updated_at" INTEGER NOT NULL DEFAULT 0
);

CREATE TABLE IF NOT EXISTS "stickers" (
	"id" TEXT PRIMARY KEY,
	"pack_id" TEXT NOT NULL REFERENCES "packs"("id") ON DELETE CASCADE,
	"name" TEXT NOT NULL,
	"emoji" TEXT NOT NULL DEFAULT '',
	"media_hash" TEXT NOT NULL,
	"width" INTEGER NOT NULL DEFAULT 0,
	"height" INTEGER NOT NULL DEFAULT 0,
	"sort_order" INTEGER NOT NULL DEFAULT 0,
	"created_at" INTEGER NOT NULL DEFAULT 0,
	UNIQUE ("pack_id", "name")
);

CREATE INDEX IF NOT EXISTS idx_stickers_pack ON stickers(pack_id);
CREATE INDEX IF NOT EXISTS idx_stickers_media_hash ON stickers(media_hash);
