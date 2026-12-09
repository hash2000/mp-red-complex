-- Способ поиска сворачиваемых блоков у языка и признак участия правила
-- в этом поиске. Существующие блочные правила (комментарии, CDATA) сразу
-- становятся сворачиваемыми; остальные языки получают режим по умолчанию.

ALTER TABLE languages ADD COLUMN fold_mode TEXT NOT NULL DEFAULT 'rules';
ALTER TABLE rules ADD COLUMN fold INTEGER NOT NULL DEFAULT 0;

UPDATE rules SET fold = 1 WHERE end_pattern IS NOT NULL;

UPDATE languages SET fold_mode = 'none' WHERE id IN ('plain-text', 'diff');
UPDATE languages SET fold_mode = 'brackets' WHERE id = 'json';
UPDATE languages SET fold_mode = 'indent' WHERE id = 'yaml';
UPDATE languages SET fold_mode = 'xml' WHERE id IN ('xml', 'html');
UPDATE languages SET fold_mode = 'fences' WHERE id = 'markdown';
UPDATE languages SET fold_mode = 'rules+brackets'
WHERE id IN ('cpp', 'csharp', 'javascript', 'typescript', 'glsl', 'css',
             'bash', 'powershell', 'sql');
UPDATE languages SET fold_mode = 'rules'
WHERE id IN ('cmake', 'makefile', 'ini');
