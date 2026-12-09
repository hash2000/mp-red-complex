# Встроенные команды консоли

Ниже перечислены команды, зарегистрированные в
`ApplicationController::initContext()` и модулях. Синтаксис общий:
`command name=value, name2=value2`.

В любом значении параметра можно сослаться на переменную контекста вызывающей
стороны: `{{имя}}` заменяется её значением до выполнения команды. Если
переменной нет, команда не выполняется, а в консоль выводится ошибка
`В контексте нет переменной: …`. Подробнее —
[Консоль и команды](README.md#подстановка-значений-переменных).

```text
echo test={{any.context.variable}}
variable action=set-many, context={{documents.active.context}}
```

## `help`

```text
help
help name=documents
help name=system-router-routes
```

- без параметров — таблица команд и глобальных переменных;
- с параметром — справка по команде или переменной. В коде используется
  значение первого параметра, поэтому имя параметра не важно; в примерах
  используется `name`.

## `system`

Обслуживание рабочей конфигурации — те же операции, что у параметров запуска
`--system-check-reset` и `--system-hard-reset` (см.
[Параметры запуска](../launch/README.md)).

```text
system action=check-reset
system action=hard-reset
```

- `check-reset` (`check`) — копирует в рабочую копию только файлы из
  `Configurations`, перезаписывая совпадающие; лишние файлы не удаляются;
- `hard-reset` (`hard`) — архивирует текущую конфигурацию в
  `backups/configuration/<ГГГГММДД-ЧЧММСС>` и приводит рабочую копию к эталону:
  обновляет все файлы и удаляет лишние.

Пользовательские данные (`data`, `users`, `profiles`, `backups`, `tools`,
`databases.yaml`) не затрагиваются. Команда не перезапускает приложение:
изменения вступают в силу после следующего запуска.

## `echo`

```text
echo name="Привет", count=3, enabled=true
```

Выводит таблицу `Name | mime-type | text` для всех параметров вызова.

Поддерживаются блоки:

```text
echo data=<<json>>{"a":1,"b":[2,3]}<</json>>
echo text=<<text>>первая строка
вторая строка<</text>>
```

`echo` — удобный способ проверить, как парсер разобрал значения и какие
mime-типы он назначил.

## `variables`, `variable`, `buffers`

Команды ConsoleModule работают с текущим контекстом — вызывающей стороной
(параметр `context=<namespace>` позволяет выбрать другой контекст).

```text
variables
variables context=.documents.editor

variable action=get, name=documents.text.encoding
variable action=get, name=documents.text.encoding, raw=true
variable action=set, name=count, value=3, mime=application/x-integer
variable action=set, name=enabled, value=true, mime=application/x-boolean
variable action=set-many, context=.documents.editor
variable action=set-many, context=.documents.editor, names=<<json>>["title","path"]<</json>>
variable action=remove, name=count

buffers
buffers context=.documents.editor
```

- `variables` — таблица видимых переменных: имя, значение, mime-типы,
  происхождение (`собственная`/`унаследованная`). Значение-объект
  (`QVariantMap`) выводится компактным JSON; `documents.active.context`
  хранится строкой.
- `variable` — `get` (по умолчанию), `set`, `set-many`, `remove`; `mime` задаёт
  тип значения (`application/x-integer`, `application/x-number`,
  `application/x-boolean`, `application/json`, `application/xml`,
  `text/x-ini`). Без `mime` сохраняются текущие типы переменной, а для новой
  переменной тип выводится из значения DSL (число, bool, JSON/XML/INI-блок);
  обычный текст получает `text/plain`. `get` показывает значение так же, как
  таблица `variables` (объект — компактным JSON), `raw=true` — только само
  значение, без таблицы.
- `set-many` перезаписывает сразу несколько переменных: значения и mime-типы
  берутся из контекста-источника (`source=<namespace>`, по умолчанию —
  вызывающая сторона), приёмник — `context`. Без `names` переносятся все
  собственные переменные источника. Служебные пометки узла маршрутизатора
  (`application/x-mp-command`, `application/x-mp-command-parameter`,
  `application/x-mp-context-variable`, `application/x-mp-context-variable-source`)
  в контекст не возвращаются. Так
  восстанавливает состояние документа узел, сохранённый кнопкой «Копировать
  узел» панели свойств (см. [Документы](../documents/README.md)).
- `buffers` — таблица видимых буферов: имя, строки, mime-типы, курсоры,
  занятость доступа писателя и происхождение. Содержимое буферов не
  читается, поэтому команда не сканирует большие файлы.

## `documents`, `info-panels`, `side-panels`

Это три экземпляра `WidgetZoneCommand`: для документов, нижних и боковых
панелей соответственно.

```text
documents action=create, target=system-router, id=router
documents action=create, target=text-editor, id=notes, path="C:/data/notes.txt"
documents action=show, id=router
documents action=close, id=notes
documents action=list
```

Параметры `create`:

| Параметр | Обязательность | Назначение |
|---|---|---|
| `target` | да | xtype или полное имя класса из `WidgetRegistry` |
| `id` | нет | ID документа; без него генерируется UUID |
| `name`, `title`, `glyph`, `tooltip` | нет | параметры фабрики/вкладки |
| остальные | нет | начальные переменные контекста документа |

Особенности:

- повторный `id` в той же зоне активирует существующий виджет;
- `id`, занятый другой зоной, — ошибка;
- синглтон всегда получает `id = xtype`;
- переменные с mime-типом `application/x-mp-shared` из контекста команды
  копируются в контекст-создатель, поэтому новый документ их видит.

`action=show`, `action=close` и `action=list` используют только `id`
(`list` не принимает параметров); `list` выводит таблицу `Id | Title | Type`.

## `users`

```text
users action=login, username=admin, password="секрет"
users action=logout
users action=register, username=admin, password="секрет"
users action=restore, seed="слово1 слово2 ...", password="новый пароль"
```

Команда работает с `UsersService` и `UsersRegistryService`; результат
выводится таблицей/сообщениями в консоль.

## `fetch-api`

Модуль FetchApi, аналог Postman: запрос собирается из переменных контекста,
ответ записывается в переменные контекста. Подробности —
[docs/fetch-api](../fetch-api/README.md).

```text
fetch-api action=show-ssl
fetch-api action=send, location="https://example.com/api"
fetch-api action=get, location="https://example.com/api"
fetch-api action=post, location="https://example.com/api",
          headers="Content-Type: application/json",
          body=<<json>>{"x":1}<</json>>, show-editor=true
fetch-api action=send, location="https://self-signed.local",
          ssl-policy=trust-custom-ca, ssl-ca-file="C:/certs/ca.pem"
fetch-api action=send, location="https://example.com/api",
          timeout-ms=0, connection-timeout-ms=5000, verbose=true
```

Параметры:

| Параметр | Назначение |
|---|---|
| `action` | `send` (отправить), HTTP-метод как сокращение (`get`, `post`, ...) либо `show-ssl` |
| `location` | адрес запроса (только адрес; `url` — устаревший алиас ответа, во входе не используется) |
| `method` | `get`, `post`, `put`, `delete`, `patch`, `head`; по умолчанию `get` |
| `params` (алиас `query`) | query-параметры: `a=1; b=2` |
| `headers` | заголовки запроса: `Name: value; Name2: value2` |
| `body` | тело запроса; для JSON используйте `<<json>>...<</json>>` |
| `ssl-policy` | `strict`, `trust-custom-ca`, `ignore-errors` |
| `ssl-ca-file` | файл CA-сертификата (PEM/DER) для `trust-custom-ca` |
| `handler` | тип обработчика; сейчас только `rest` |
| `timeout-ms` | ожидание ответа, мс; `0` — бесконечно, без параметра — значение приложения |
| `connection-timeout-ms` | ожидание подключения, мс; настраивается отдельно |
| `verbose` | `true` — печатать в консоль собранный запрос |
| `content-type` | `Content-Type` запроса, если его нет в `headers` |
| `show-editor` | `true` — открыть тело ответа в text-editor |

Результат запроса пишется в контекст: `data`, `content-type`, `response-headers`,
`status-code`, `status-text`, `error`, `error-code`, `elapsed-ms`, `size`,
`response-url` (и устаревший `url`), `method`. Туда же пишется `request` —
собранный запрос (метод, URL с query, заголовки, тело) в JSON; `location`
остаётся тем, что передали в запросе. После завершения отправляется событие
`fetch-api.complete`. Из консоли результат попадает в глобальный контекст,
из документа — в контекст документа.

## `system-router-routes`

```text
system-router-routes
```

Выводит плоскую таблицу всех узлов `nodes`:

- `id`;
- `parent_id`;
- `name`;
- `properties` — свойства узла (mime-типы и значение).

Команда обходит дерево рекурсивно, включая лениво загруженные узлы.

## `buffer`, `buffer-cursor`, `buffer-edit`, `buffer-read`

Команды TextEditorModule для именованных буферов `CommandContext`
(`ContextBuffer`). Буфер передаётся между контекстами по ссылке и хранит
строки, mime-типы и курсоры; чтение и правка выполняются сразу по всем
курсорам. Подробно — [Буферы контекста](../contexts/README.md#8-буферы-контекста).

```text
buffer action=create, name=doc, text="первая\nвторая", mime=text/plain
buffer action=load, name=doc, path=big.txt, encoding=UTF-8
buffer action=save, name=doc, path=copy.txt
buffer action=copy, name=doc, target=backup
buffer action=share, name=doc, target-context=.documents.editor, target=doc
buffer action=list
buffer action=info, name=doc
buffer action=remove, name=doc

buffer-cursor action=set, name=doc, line=0, column=0
buffer-cursor action=add, name=doc, line=2, column=4
buffer-cursor action=line-end, name=doc, select=true
buffer-cursor action=by, name=doc, columns=3, select=true
buffer-cursor action=select-all, name=doc
buffer-cursor action=list, name=doc

buffer-edit action=insert, name=doc, text="вставка"
buffer-edit action=backspace, name=doc
buffer-edit action=replace-range, name=doc, start-line=0, start-column=0,
            end-line=0, end-column=3, text="замена"

buffer-read action=size, name=doc
buffer-read action=text, name=doc, to=data
buffer-read action=lines, name=doc, to=rows
buffer-read action=into, name=doc, target=backup
```

Общие параметры:

| Параметр | Назначение |
|---|---|
| `action` | действие команды (см. справку `help name=buffer`) |
| `name` | имя буфера; обязательно для всех действий, кроме `buffer action=list` |
| `context` | namespace рабочего контекста; по умолчанию вызывающая сторона |
| `target` / `target-context` | имя и контекст получателя для `share`/`copy`/`into` |
| `text` / `from` | текст или имя переменной контекста, откуда взять текст |
| `mime` | mime-типы через `|` (например, `text/plain|application/json`) |
| `select` | `true` — перемещать курсоры с сохранением якоря (выделение) |
| `all` | `true` — читать весь буфер, а не выделение |

`buffer action=share` кладёт в получатель тот же `shared_ptr`, поэтому правки
видны всем владельцам. `buffer action=copy` создаёт независимую копию:
изменения копии не влияют на источник, а существующий буфер с тем же именем
заменяется копией.

Доступ к содержимому — один писатель, много читателей. Если с буфером работает
редактор-писатель, команды `set-text`, `clear`, `buffer-edit` и
`buffer-read action=into` не меняют буфер и сообщают, что он занят. После того
как писатель отдал доступ (кнопка 🔒 в документе или
`releaseBufferWriteAccess()`), команды снова могут писать.

## См. также

- [Синтаксис и разработка команд](README.md)
- [Узлы SystemRouter](../system-router/nodes.md)
- [Скрипты SystemRouter](../system-router/scripts.md)
