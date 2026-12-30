DELETE FROM rules WHERE language_id = 'markdown' AND style IN ('list', 'table');

INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^[\s]*[-*+] .*$', NULL, 'list', 35);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^[\s]*\d+\. .*$', NULL, 'list', 35);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^\|[\s\-:]+\|', NULL, 'table', 40);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('markdown', '^\|[^\n]+\|$', NULL, 'table', 41);
