-- Удалить языки, добавленные миграцией JavaScript/TypeScript, и их правила.
DELETE FROM rules WHERE language_id IN ('javascript', 'typescript');
DELETE FROM languages WHERE id IN ('javascript', 'typescript');
