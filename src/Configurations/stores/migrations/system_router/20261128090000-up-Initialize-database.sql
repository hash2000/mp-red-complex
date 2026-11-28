-- Схема хранилища system_router (модуль SystemRouter).
--
-- Миграция описывает актуальную схему целиком: история изменений не хранится,
-- потому что выпусков программы ещё не было. Для узлов дерева действуют
-- правила LazyNodesDataProviderDb: свойства лежат в <table>_properties и
-- <table>_properties_mime_types, значения свойств хранятся в них текстом.
-- Других таблиц нет: скрипт команды — это значение свойства узла.

-- Узлы дерева. expanded — признак «узел всегда открыт»: такие ветки
-- загружаются сразу вместе с вложенными узлами.
CREATE TABLE IF NOT EXISTS "nodes" (
	"id" INTEGER NOT NULL PRIMARY KEY AUTOINCREMENT,
	"parent_id" INTEGER,
	"name" TEXT NOT NULL,
	"expanded" INTEGER NOT NULL DEFAULT 0,
	CONSTRAINT "FK_nodes_parent_id" FOREIGN KEY ("parent_id") REFERENCES "nodes"("id") ON DELETE CASCADE ON UPDATE CASCADE
);

CREATE INDEX IF NOT EXISTS "IX_nodes_parent_id" ON "nodes"("parent_id");

-- Свойства узла: значение строкой, ключ (source_id, name).
CREATE TABLE IF NOT EXISTS "nodes_properties" (
	"source_id" INTEGER NOT NULL,
	"name" TEXT NOT NULL,
	"value" TEXT,
	CONSTRAINT "PK_nodes_properties" PRIMARY KEY ("source_id", "name"),
	CONSTRAINT "FK_nodes_properties_source_id" FOREIGN KEY ("source_id") REFERENCES "nodes"("id") ON DELETE CASCADE ON UPDATE CASCADE
);

CREATE INDEX IF NOT EXISTS "IX_nodes_properties_source_id" ON "nodes_properties"("source_id");

-- Mime-типы свойств: ключ — все поля. Порядок строк (rowid) сохраняет порядок
-- mime-типов свойства, первый тип задаёт редактор значения.
CREATE TABLE IF NOT EXISTS "nodes_properties_mime_types" (
	"source_id" INTEGER NOT NULL,
	"property_name" TEXT NOT NULL,
	"name" TEXT NOT NULL,
	CONSTRAINT "PK_nodes_properties_mime_types" PRIMARY KEY ("source_id", "property_name", "name"),
	CONSTRAINT "FK_nodes_properties_mime_types_property" FOREIGN KEY ("source_id", "property_name") REFERENCES "nodes_properties"("source_id", "name") ON DELETE CASCADE ON UPDATE CASCADE
);

CREATE INDEX IF NOT EXISTS "IX_nodes_properties_mime_types_property" ON "nodes_properties_mime_types"("source_id", "property_name");

