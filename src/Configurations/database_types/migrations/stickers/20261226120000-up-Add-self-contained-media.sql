ALTER TABLE stickers ADD COLUMN mime TEXT NOT NULL DEFAULT 'image/png';
ALTER TABLE stickers ADD COLUMN data BLOB;
ALTER TABLE stickers ADD COLUMN duration_ms INTEGER NOT NULL DEFAULT 0;
ALTER TABLE stickers ADD COLUMN last_used_at INTEGER NOT NULL DEFAULT 0;

CREATE INDEX IF NOT EXISTS idx_stickers_pack_media_hash
	ON stickers(pack_id, media_hash);
