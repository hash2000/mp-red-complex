-- Откат схемы text_editor: удаляются все таблицы кеша редакторов.
DROP INDEX IF EXISTS "IX_sessions_updated_at";
DROP TABLE IF EXISTS "sessions";
DROP INDEX IF EXISTS "IX_spill_session_id";
DROP TABLE IF EXISTS "spill";
