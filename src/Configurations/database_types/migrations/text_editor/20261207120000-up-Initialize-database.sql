-- Схема кеша текстовых редакторов (модуль TextEditorModule).
--
-- Одна база на все открытые файлы: разделение идёт по session_id, а не по
-- отдельной базе на документ. Миграция описывает актуальную схему целиком.
--
-- session_id — идентификатор сессии, который выдаёт TextCacheService. Для
-- буфера контекста это namespace контекста плюс имя буфера, например
-- `.documents.editor-1.editor-md.data`; для документа — его id.

-- Выгруженные страницы модели: data — BLOB с записью страницы (строки в
-- формате PagedDocumentBuffer, версия внутри). Запись только дописывается,
-- поэтому копия модели может читать те же строки, пока редактор пишет новые.
CREATE TABLE IF NOT EXISTS "spill" (
	"id" INTEGER PRIMARY KEY AUTOINCREMENT,
	"session_id" TEXT NOT NULL,
	"data" BLOB NOT NULL
);

CREATE INDEX IF NOT EXISTS "IX_spill_session_id" ON "spill"("session_id");

-- Состояние сессии для автовосстановления: путь и кодировка файла, заголовок,
-- признак несохранённых правок, состояние модели (buffer_state), история
-- отмены и повтора (history_state), курсоры, прокрутка и дополнительные
-- курсоры многокурсорного режима (extra_cursors).
CREATE TABLE IF NOT EXISTS "sessions" (
	"id" TEXT NOT NULL PRIMARY KEY,
	"path" TEXT NOT NULL DEFAULT '',
	"encoding" TEXT NOT NULL DEFAULT 'UTF-8',
	"title" TEXT NOT NULL DEFAULT '',
	"modified" INTEGER NOT NULL DEFAULT 0,
	"buffer_state" BLOB,
	"history_state" BLOB,
	"cursor_line" INTEGER NOT NULL DEFAULT 0,
	"cursor_column" INTEGER NOT NULL DEFAULT 0,
	"anchor_line" INTEGER NOT NULL DEFAULT 0,
	"anchor_column" INTEGER NOT NULL DEFAULT 0,
	"scroll" INTEGER NOT NULL DEFAULT 0,
	"extra_cursors" BLOB,
	"updated_at" INTEGER NOT NULL DEFAULT 0
);

-- Список сессий для восстановления идёт от недавно обновлённых.
CREATE INDEX IF NOT EXISTS "IX_sessions_updated_at" ON "sessions"("updated_at");
