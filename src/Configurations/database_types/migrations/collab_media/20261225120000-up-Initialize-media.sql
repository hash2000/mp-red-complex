CREATE TABLE IF NOT EXISTS "media_items" (
	"hash" TEXT PRIMARY KEY,
	"mime" TEXT NOT NULL DEFAULT 'application/octet-stream',
	"size" INTEGER NOT NULL DEFAULT 0,
	"width" INTEGER NOT NULL DEFAULT 0,
	"height" INTEGER NOT NULL DEFAULT 0,
	"duration_ms" INTEGER NOT NULL DEFAULT 0,
	"data" BLOB NOT NULL,
	"created_at" INTEGER NOT NULL DEFAULT 0,
	"last_used_at" INTEGER NOT NULL DEFAULT 0
);

CREATE INDEX IF NOT EXISTS idx_media_items_last_used
	ON media_items(last_used_at);
