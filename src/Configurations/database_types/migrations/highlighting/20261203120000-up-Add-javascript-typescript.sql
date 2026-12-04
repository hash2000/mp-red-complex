-- JavaScript и TypeScript: простые правила подсветки.
-- Стили те же, что у остальных языков (комментарии, строки, ключевые слова,
-- числа, функции, операторы), поэтому цвета берутся из темы без правок.

INSERT INTO languages (id, name, mime, icon, extensions) VALUES ('javascript', 'JavaScript', 'text/javascript', NULL, '.js,.mjs,.cjs,.jsx');
INSERT INTO languages (id, name, mime, icon, extensions) VALUES ('typescript', 'TypeScript', 'application/typescript', NULL, '.ts,.mts,.cts,.tsx');

INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('javascript', '//[^\n]*', NULL, 'comment', 5);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('javascript', '/\*', '\*/', 'comment', 5);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('javascript', '`(?:[^`\\]|\\.)*`', NULL, 'string', 6);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('javascript', '"(?:[^"\\]|\\.)*"', NULL, 'string', 6);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('javascript', '''(?:[^''\\]|\\.)*''', NULL, 'string', 6);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('javascript', '\b(async|await|break|case|catch|class|const|continue|debugger|default|delete|do|else|export|extends|finally|for|from|function|get|if|import|in|instanceof|let|new|of|return|set|static|super|switch|this|throw|try|typeof|var|void|while|with|yield)\b', NULL, 'keyword', 10);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('javascript', '\b(true|false|null|undefined|NaN|Infinity)\b', NULL, 'constant', 11);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('javascript', '\b(console|document|window|globalThis|process|require|module|exports|Promise|Math|JSON|Object|Array|String|Number|Boolean|Date|RegExp|Map|Set|Symbol|Error|Intl|Reflect|Proxy)\b', NULL, 'builtin', 12);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('javascript', '\b(function|class)\s+[A-Za-z_$][\w$]*', NULL, 'function', 8);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('javascript', '\b[A-Za-z_$][\w$]*(?=\s*\()', NULL, 'function', 9);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('javascript', '\b0[xX][0-9a-fA-F]+n?\b|\b0[bB][01]+n?\b|\b0[oO][0-7]+n?\b|\b[0-9]+\.?[0-9]*(?:[eE][+-]?[0-9]+)?n?\b', NULL, 'number', 7);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('javascript', '\b[A-Za-z_$][\w$]*\b(?=\s*:(?!:))', NULL, 'property', 13);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('javascript', '=>|===|!==|==|!=|<=|>=|&&|\|\||\?\?|\?\.|\+\+|--|\+=|-=|\*=|/=|%=|\*\*|[+\-*/%=<>!&|^~?]', NULL, 'operator', 30);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('javascript', '/(?:[^/\\\n\[]|\\.|\[(?:[^\]\\]|\\.)*\])+/[gimsuy]*', NULL, 'escape', 14);

INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('typescript', '//[^\n]*', NULL, 'comment', 5);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('typescript', '/\*', '\*/', 'comment', 5);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('typescript', '`(?:[^`\\]|\\.)*`', NULL, 'string', 6);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('typescript', '"(?:[^"\\]|\\.)*"', NULL, 'string', 6);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('typescript', '''(?:[^''\\]|\\.)*''', NULL, 'string', 6);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('typescript', '\b(abstract|as|async|await|break|case|catch|class|const|continue|declare|default|delete|do|else|enum|export|extends|finally|for|from|function|get|if|implements|import|in|infer|instanceof|interface|is|keyof|let|namespace|new|of|override|private|protected|public|readonly|return|set|static|super|switch|this|throw|try|type|typeof|var|void|while|with|yield)\b', NULL, 'keyword', 10);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('typescript', '\b(true|false|null|undefined|NaN|Infinity)\b', NULL, 'constant', 11);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('typescript', '\b(string|number|boolean|any|unknown|never|void|object|symbol|bigint|object|this|true|false|readonly)\b(?=\s*[;,)\]}>]|\s*=)', NULL, 'type', 12);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('typescript', '\b(console|document|window|globalThis|process|require|module|exports|Promise|Math|JSON|Object|Array|String|Number|Boolean|Date|RegExp|Map|Set|Symbol|Error|Intl|Reflect|Proxy)\b', NULL, 'builtin', 12);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('typescript', '\b(function|class|interface|enum|type)\s+[A-Za-z_$][\w$]*', NULL, 'function', 8);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('typescript', '\b[A-Za-z_$][\w$]*(?=\s*\()', NULL, 'function', 9);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('typescript', '\b0[xX][0-9a-fA-F]+n?\b|\b0[bB][01]+n?\b|\b0[oO][0-7]+n?\b|\b[0-9]+\.?[0-9]*(?:[eE][+-]?[0-9]+)?n?\b', NULL, 'number', 7);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('typescript', '\b[A-Za-z_$][\w$]*\b(?=\s*:(?!:))', NULL, 'property', 13);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('typescript', '=>|===|!==|==|!=|<=|>=|&&|\|\||\?\?|\?\.|\+\+|--|\+=|-=|\*=|/=|%=|\*\*|[+\-*/%=<>!&|^~?]', NULL, 'operator', 30);
INSERT INTO rules (language_id, pattern, end_pattern, style, priority) VALUES ('typescript', '/<[^>\n]+>/', NULL, 'type', 14);
