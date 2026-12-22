-- Состояние одной доски. Файл базы соответствует одной доске, поэтому
-- строка всегда одна (id = 1); state — JSON Board::toJson().
CREATE TABLE IF NOT EXISTS "board_state" (
	"id" INTEGER PRIMARY KEY CHECK ("id" = 1),
	"format" TEXT NOT NULL DEFAULT 'redcomplex-board',
	"state" TEXT NOT NULL DEFAULT '{}',
	"updated_at" INTEGER NOT NULL DEFAULT 0
);

-- Общий список недавних досок. Используется только в базе по умолчанию
-- (data/board.db); в файлах конкретных досок таблица не заполняется.
CREATE TABLE IF NOT EXISTS "board_recent" (
	"path" TEXT PRIMARY KEY,
	"title" TEXT NOT NULL DEFAULT '',
	"opened_at" INTEGER NOT NULL DEFAULT 0
);
