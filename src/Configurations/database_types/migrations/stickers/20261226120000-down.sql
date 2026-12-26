DROP INDEX IF EXISTS idx_stickers_pack_media_hash;
ALTER TABLE stickers DROP COLUMN last_used_at;
ALTER TABLE stickers DROP COLUMN duration_ms;
ALTER TABLE stickers DROP COLUMN data;
ALTER TABLE stickers DROP COLUMN mime;
