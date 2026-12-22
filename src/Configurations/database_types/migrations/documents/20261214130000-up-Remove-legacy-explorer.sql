-- Удаление легаси-проводника System.Panels.Explorer: класса больше нет в
-- реестре, его теги и сохранённые сессии не должны восстанавливаться.
DELETE FROM "document_tags"
WHERE "class_name" = 'System.Panels.Explorer';

DELETE FROM "document_sessions"
WHERE "class_name" = 'System.Panels.Explorer';
