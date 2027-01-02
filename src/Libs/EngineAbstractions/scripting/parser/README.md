## Общее

Собственный парсер 

## Пример кода

### Комментарии
```
// однострочный комментарий
/*
	Многострочный комментарий
*/
```
### Типы данных
* `var` - тип определяется по правому выражению
* `string` - строковый тип, `mime type` text/plane
	* `<<text>><</text>>` - строковый тип, многострочный, `mime type` text/plane
	* `<<json>><</json>>` - строковый тип, многострочный, `mime type` application/json
	* `<<xml>><</xml>>` - строковый тип, многострочный, `mime type` text/xml
	* `<<ini>><</ini>>` - строковый тип, многострочный, `mime type` text/x-ini
* `bool` - истина `true`/ложь `false`
* `vec` - векстор (x, y, z)
* `numbeer` - числовое значение
	* поддерживается целый формат
	* поддерживается дробный фломат, разделитель - точка
	* поддерживается разделитель разрядов - нижнее подчёркивание
	* отрицательные значения - перед числом знак минус 
	* положительные значения - перед числом нет знача или знак плюс


### Атрибуты
Пишутся после типа данных к квадратных скобках.
Могут иметь параметры в круглых скобках, перечисленные через запятую.
```
string[attr1, attr2(100, <<text>>
	this is a variable
	has a data type, attributes and name
<</text>>)]
	variable_name;
```

### Переменные
```
// Переменная без значения
string variable

var[attr1, attr2(100, <<text>>
	this is a variable with attributes
	has value of application/json format
<</text>>)]
	variable_name: <<json>>
	{
		"items": [
			"one",
			"two",
			"three"
		] 
	}
	<</json>>;
```

### Биндинг
Чтобы сослаться на значение другой переменной, нужно использовать биндинг - {{сейчас можно привязаять только переменную, дальше, возможно можно будет привязывать на выразение}}.
```
var variable_source: 1000;
var variable_bind: {{.variable_source}} // binding
// roadmap
var variable_bind: {{.variable_source1 | .variable_source2}}

```
Изменение `variable_source` сигнализирует переменной `variable_bind` об обновлении.
Изменение `variable_bind` никак не влияет на `variable_source`

### Подключение скриптов #include
Для подключение других скриптов можно использовать директиву #include.
```
#include "base/utils.script"
```

### Команды
Строка вызова команды разбирается `ParserCommand` (`parser/commands/`).
Формат: имя команды, затем параметры `имя=значение`, разделённые запятой.

```
echo name="текст с пробелами", count=3, enabled=true
windows action=create, target=fetch-api
```

* имя команды и имя параметра — буква или `_`, далее буквы, цифры, `_`, `.`, `-`;
* значение без кавычек читается до пробела или запятой и считается строкой (`text/plane`);
* значения в кавычках, числа, `true`/`false` и блоки `<<json>>…<</json>>`, `<<xml>>…<</xml>>`, `<<ini>>…<</ini>>`, `<<text>>…<</text>>` разбираются `ParserValue`.

### Markdown
Текст (сообщения чата, заметки) разбирает `markdown/` — не DSL, а отдельный
разбор в блоки содержимого:

```
Markdown::BlockList blocks = Markdown::parse(text);
```

* блоки (`markdown_blocks.h`): текст с абзацами и фрагментами, заголовок h1–h6,
  код с языком, таблица, картинка и gif, список (маркированный, нумерованный,
  вложенный, чек-лист);
* фрагменты (`TextRun`) — жирный, курсив, зачёркнутый, подчёркнутый, `код`,
  `{color:#RRGGBB}цвет{/color}` и стикер `:sticker:имя:`;
* `Markdown::toPlainText()` — текст без разметки для поиска и копирования,
  `Markdown::toMarkdown()` — сборка блоков обратно в markdown.

Модель и парсер не знают о виджетах: блоки в Qt-виджеты превращает лента
(`Libs/Feed`, см. [ленту](../../../../../docs/feed/README.md)). Формат карточки
`MarkdownCardFormat` (`Libs/Feed/formats/markdown/`) реализует общий контракт
`IFeedCardFormat` поверх этого парсера и `toMarkdown()`.
