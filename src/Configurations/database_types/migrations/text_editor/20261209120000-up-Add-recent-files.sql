-- Список ранее открытых файлов для меню «Открыть заново».
CREATE TABLE IF NOT EXISTS "recent_files" (
	"path" TEXT NOT NULL PRIMARY KEY,
	"title" TEXT NOT NULL DEFAULT '',
	"opened_at" INTEGER NOT NULL DEFAULT 0
);

CREATE INDEX IF NOT EXISTS "IX_recent_files_opened_at"
	ON "recent_files"("opened_at");
