-- Удалить языки, добавленные второй миграцией, и их правила.
DELETE FROM rules WHERE language_id IN ('xml', 'sql', 'yaml', 'cpp', 'csharp', 'cmake', 'makefile', 'diff', 'ini', 'powershell');
DELETE FROM languages WHERE id IN ('xml', 'sql', 'yaml', 'cpp', 'csharp', 'cmake', 'makefile', 'diff', 'ini', 'powershell');
