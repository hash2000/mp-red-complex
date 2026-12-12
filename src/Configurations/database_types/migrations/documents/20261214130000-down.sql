-- Откат удаления легаси-проводника: возвращаем только теги, сессии не
-- восстанавливаются (класс удалён из кода).
INSERT OR IGNORE INTO "document_tags" ("class_name", "tag") VALUES
	('System.Panels.Explorer', 'panel'),
	('System.Panels.Explorer', 'explorer');
