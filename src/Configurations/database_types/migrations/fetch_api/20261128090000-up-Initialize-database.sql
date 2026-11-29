-- Схема хранилища fetch_api (модуль FetchApi).
--
-- Миграция описывает актуальную схему целиком: история изменений не хранится,
-- потому что выпусков программы ещё не было. Таблица queries повторяет формат
-- дерева LazyNodesDataProviderDb: значения свойств — в queries_properties,
-- mime-типы — в queries_properties_mime_types.

-- Запросы: дерево запросов модуля. expanded — признак «узел всегда открыт».
CREATE TABLE IF NOT EXISTS "queries" (
	"id" INTEGER NOT NULL PRIMARY KEY AUTOINCREMENT,
	"parent_id" INTEGER,
	"name" TEXT NOT NULL,
	"expanded" INTEGER NOT NULL DEFAULT 0,
	CONSTRAINT "FK_queries_parent_id" FOREIGN KEY ("parent_id") REFERENCES "queries"("id") ON DELETE CASCADE ON UPDATE CASCADE
);

CREATE INDEX IF NOT EXISTS "IX_queries_parent_id" ON "queries"("parent_id");

-- Свойства запроса: значение строкой, ключ (source_id, name).
CREATE TABLE IF NOT EXISTS "queries_properties" (
	"source_id" INTEGER NOT NULL,
	"name" TEXT NOT NULL,
	"value" TEXT,
	CONSTRAINT "PK_queries_properties" PRIMARY KEY ("source_id", "name"),
	CONSTRAINT "FK_queries_properties_source_id" FOREIGN KEY ("source_id") REFERENCES "queries"("id") ON DELETE CASCADE ON UPDATE CASCADE
);

CREATE INDEX IF NOT EXISTS "IX_queries_properties_source_id" ON "queries_properties"("source_id");

-- Mime-типы свойств: ключ — все поля. Порядок строк (rowid) сохраняет порядок
-- mime-типов свойства, первый тип задаёт редактор значения.
CREATE TABLE IF NOT EXISTS "queries_properties_mime_types" (
	"source_id" INTEGER NOT NULL,
	"property_name" TEXT NOT NULL,
	"name" TEXT NOT NULL,
	CONSTRAINT "PK_queries_properties_mime_types" PRIMARY KEY ("source_id", "property_name", "name"),
	CONSTRAINT "FK_queries_properties_mime_types_property" FOREIGN KEY ("source_id", "property_name") REFERENCES "queries_properties"("source_id", "name") ON DELETE CASCADE ON UPDATE CASCADE
);

CREATE INDEX IF NOT EXISTS "IX_queries_properties_mime_types_property" ON "queries_properties_mime_types"("source_id", "property_name");
