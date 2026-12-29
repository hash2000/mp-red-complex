-- Списки и таблицы Markdown: цветом выделяются только маркеры (стиль list_marker)
-- и разделители ячеек (стиль table), а текст пунктов и ячеек остаётся обычным
-- цветом текста. Старые правила list и table красили всю строку целиком.

DELETE FROM rules WHERE language_id = 'markdown' AND style IN ('list', 'table');

INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^[\s]*\|[\s\-:|]+\|?$', NULL, 'table', 40);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '\|', NULL, 'table', 41);
