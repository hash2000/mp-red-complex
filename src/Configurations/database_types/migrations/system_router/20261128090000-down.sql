-- Откат схемы system_router: удаляются все таблицы хранилища.
DROP TABLE IF EXISTS "nodes_properties_mime_types";
DROP TABLE IF EXISTS "nodes_properties";
DROP TABLE IF EXISTS "nodes";
