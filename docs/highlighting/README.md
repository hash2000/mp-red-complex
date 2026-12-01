# Подсветка

Подсветка разделена на три независимые части:

| Часть | Где лежит | За что отвечает |
|-------|-----------|-----------------|
| Цвета | `assets/themes/{тема}/highlighting.yaml` и `highlighting/*.yaml` | группы стилей (`comment`, `keyword`, ...) |
| Правила | база данных `highlighting` (`data/highlighting.db`) | какие участки текста к какому стилю относятся |
| Обработчики | `src/Libs/BaseWidgets/editor/highlights` | разбор строки, вложенные языки, состояние |

Такое разделение позволяет менять тему, не трогая правила, и добавлять язык
в базу, не меняя код. Правила из `Configurations/highlighting/languages/*.yaml`
остались как seed-данные миграции и запасной источник, если база недоступна.

## Цвета темы

`HighlightTheme` читает `highlighting.yaml` и дополнительные файлы из
каталога `highlighting/`. В теме только стили:

```yaml
styles:                       # общие группы для всех языков
  comment: { foreground: "#6A9955", italic: true }
  keyword: { foreground: "#569CD6", bold: true }

languages:                    # частные варианты
  markdown:
    heading1: { foreground: "#569CD6", bold: true, pointSize: 24 }
```

Правило ссылается на имя группы; язык получает `{язык}.{группа}`, если такая
есть, иначе общую `{группа}`. Поэтому «комментарии везде одного цвета» —
это одна группа, а заголовки Markdown разного размера — отдельный файл темы.

## Простые правила

`SimpleHighlightRules` — база правил языка. Правило бывает двух видов:

- `pattern` — регулярное выражение, все совпадения получают стиль;
- `start`/`end` — многострочный участок с одним стилем; состояние хранится
  целым числом в блоке текста (`0` — вне участка, иначе номер правила).

База не знает о вложенных языках и динамических блоках: это «простые»
правила. Форматы стилей находятся в теме один раз при загрузке, поэтому
подсветка строки не обращается к словарю стилей.

Правила и их формат описаны в `Configurations/highlighting/README.md`.

## База данных правил

В приложении правила хранятся в SQLite-базе типа `highlighting`
(по умолчанию `data/highlighting.db` профиля). Тип объявлен в
`Configurations/database_types/highlighting.yaml`; его единственная миграция
создаёт таблицы и сразу вставляет существующие языки и правила:

```sql
CREATE TABLE languages (
  id TEXT NOT NULL PRIMARY KEY,
  name TEXT NOT NULL,
  mime TEXT NOT NULL,
  icon TEXT,
  extensions TEXT NOT NULL            -- через запятую: ".json,.jsonc"
);

CREATE TABLE rules (
  language_id TEXT NOT NULL,          -- ссылка на languages.id
  pattern TEXT NOT NULL,              -- регулярное выражение или начало блока
  end_pattern TEXT,                   -- NULL — обычное правило, иначе конец блока
  style TEXT NOT NULL,                -- группа стилей темы
  priority NUMBER
);
```

`LanguageDbProvider` (`Content/TextEditorModule/data_providers`) читает эти
таблицы и сохраняет изменения. Если `end_pattern` равно `NULL`, правило
считается обычным `pattern`; иначе `pattern` — начало, а `end_pattern` —
конец многострочного участка.

Схема не хранит признак обработчика и опции регулярных выражений: сложные
обработчики встроенные, поэтому `markdown` и `html` определяются по
идентификатору языка, остальные используют простые правила. При
необходимости флаги можно задать внутри самого выражения (`(?i)` и т.п.).

Если база недоступна (старый профиль без типа, ошибка миграции), сервис
читает YAML из `highlighting/languages` и `highlighting/users` — подсветка
продолжает работать. Профиль от предыдущей версии получает тип базы
`highlighting` из эталонной конфигурации автоматически (см.
[типы баз](../database-types/README.md)).

## Обработчики

`IHighlightHandler` подсвечивает строку и возвращает состояние следующей:

```cpp
int highlightLine(const QString& text, int state,
    const HighlightSpanVisitor& visitor) const;
```

`HighlightSpan` содержит границы и указатель на формат из темы. Обработчик не
зависит от `QTextDocument`, поэтому одна и та же логика работает в
`QSyntaxHighlighter`, в paged-редакторе и в любом списке блоков (например,
сообщения чата: на каждое сообщение достаточно вызвать
`language->handler->highlightLine`).

Встроенные обработчики (каталог
`src/Libs/BaseWidgets/editor/highlights/handlers`):

- `SimpleRuleHighlightHandler` — применяет `SimpleHighlightRules`;
- `MarkdownHighlightHandler` — блоки кода с ограждением и языком, делегирование
  подсветки содержимого вложенному языку;
- `HtmlHighlightHandler` — комментарии, CDATA, серверные вставки,
  многострочные теги, содержимое `<script type="application/json">` и
  `<style>`.

## Сервис языков

`LanguageService` (`src/Libs/BaseWidgets/editor/languages`) — единственное
место, которое знает, как язык связан с файлом:

- получает правила из `ILanguageDefinitionProvider` (в приложении —
  `LanguageDbProvider` над базой `highlighting`), при недоступности базы —
  из `highlighting/languages` и `highlighting/users`;
- ищет язык по идентификатору, расширению, mime-типу и пути файла;
- владеет обработчиками и подключает им поиск вложенных языков;
- сохраняет изменения (`saveUserLanguage`, `removeUserLanguage`) в тот же
  источник, из которого прочитаны правила.

Профиль может остаться от предыдущей версии приложения: в его теме ещё нет
`highlighting.yaml`, нет типа базы `highlighting` и каталога
`highlighting/languages`. Стили и правила в этом случае читаются из
эталонной конфигурации (`path.configurations`: `Configurations` рядом с
приложением или `src/Configurations` в дереве исходников), а тип базы
добавляется в конфигурацию автоматически. Поэтому после обновления
приложения подсветка, выбор языка и база правил работают и без ручного
обновления профиля; обновить остальные части конфигурации можно командой
`/update-config` у `RedComplex.cmd`.

При перезагрузке язык обновляется на месте, поэтому указатели, выданные
редакторам, остаются действительными. Форматтер подбирается по `mimeType`
языка (`FormatterPluginManager::formatter(LanguageInfo)`).

## Адаптеры

- `Highlighter` (`QSyntaxHighlighter`) — редактор на `QTextDocument`:
  полная или ленивая подсветка видимых строк, ограничение длины строки;
- `PagedTextHighlighter` — виртуальный редактор больших файлов: состояние
  разбора кэшируется контрольными точками, после правки сбрасывается от
  изменённой строки.

## Пользовательский документ

`HighlightingRulesDocument` (TextEditorModule, xtype `highlighting-rules`)
позволяет добавить язык и правила в интерфейсе; сохранение пишет их в базу
`highlighting` и сразу применяет. При отсутствии базы документ пишет YAML в
`highlighting/users` профиля. Эталонная конфигурация при этом не меняется.
