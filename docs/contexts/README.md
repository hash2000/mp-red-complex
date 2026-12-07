# Контексты

`CommandContext` — узел дерева контекстов приложения. Через него команды,
документы и панели обмениваются переменными, буферами и событиями, не зная
друг о друге напрямую. Реализация: `src/Libs/Engine/scripting/command_context.*`.

## 1. Дерево контекстов

- Корневой контекст создаёт `CommandController`; его namespace — `.`.
- `createScopedContext(name)` создаёт дочерний контекст и регистрирует его в
  namespace глобального контекста. Повторные вызовы дают разные узлы, если
  namespace ещё не занят; для поиска используйте `context(ns)`.
- Namespace вложенного контекста имеет вид `.родитель.ребёнок`, например
  `.database.types.system_router`.
- Владелец контекста хранит `std::shared_ptr`. Ссылки на детей в реестре —
  слабые: если родитель не держит `shared_ptr`, узел может исчезнуть.
- Контексты команд, создаваемые `CommandProcessor`, **не регистрируются** в
  глобальном дереве и живут только на время вызова команды.

```cpp
auto database = controller->globalContext()->createScopedContext("database");
auto types = database->createScopedContext("types");
auto systemRouter = types->createScopedContext("system_router");

auto found = controller->globalContext()->context(".database.types.system_router");
```

Для одноразовой работы создавайте дочерний контекст и сохраняйте его в
`shared_ptr` на всё время операции. Не сохраняйте `CommandContext*` дольше,
чем живёт владелец.

## 2. Режимы переменных

Режим задаётся `setVariablesMode()` и может меняться в любой момент.

| Режим | Чтение | Запись |
|---|---|---|
| `Lazy` | читает значение базового контекста | при записи создаёт собственную копию; база не меняется |
| `Mutable` | читает базовое значение | пишет общую переменную базового контекста |
| `ReadOnly` | читает базовое значение | запрещена, `setVariable()` возвращает `false` |
| `Atomic` | при переключении получает копию видимых переменных | дальше живёт изолированно |

Собственные переменные контекста изолированы в любом режиме. Именно поэтому
контекст документа обычно работает как `Lazy`: он видит переменные создателя,
но его изменения не затирают контекст-создатель.

Контекст команды создаётся с режимом `Mutable`: команда видит переменные
вызывающей стороны и может писать в них. Параметры командной строки
записываются в контекст команды **до** переключения в `Mutable`, поэтому они
остаются собственными переменными команды.

### Правила контекста (interceptor)

У каждого контекста есть правила — `IContextInterceptor`
(`src/Libs/Engine/scripting/command_context/i_context_interceptor.h`).
Стандартные правила реализует `StandardContextInterceptor` — это текущее
поведение системы: документ создаётся в `.documents.{id}`, режим не меняется,
переменные и события разрешены.

Правила роли создаёт фабрика `createContextInterceptor(DocumentRule rule)`.
Роль описывает (`DocumentRule`, `src/Libs/Engine/scripting/command_context/`):

- в каком контексте создаётся документ (`scopeName()`);
- живёт ли документ прямо в этом контексте (`documentLivesInScope()`);
- режим переменных контекста (`variablesMode()`);
- разрешены ли запись/удаление переменных и отправка событий
  (`canSetVariable()`, `canRemoveVariable()`, `canFireEvent()`).

Проверки правил **приоритетнее** `VariablesMode`: если interceptor запрещает
операцию, режим переменных её не разрешит. Роли:

| Роль | Контекст | Режим |
|---|---|---|
| `DocumentRule::Document` | `.documents.{id}` | `Lazy` (стандартные правила) |
| `DocumentRule::SystemOptions` | `.options` | `Mutable` |

```cpp
auto context = creator->createDocumentContext("system-options",
    DocumentRule::SystemOptions);
// context->nameSpace() == ".options"
// context->variablesMode() == VariablesMode::Mutable

// Свои правила можно назначить и вручную (например, в тестах):
context->setInterceptor(std::make_unique<MyInterceptor>());
```

## 3. Переменные

```cpp
context->setVariable("count", 3);
context->setVariableMimeType("count", "application/x-integer");

const int count = context->variable("count", 0).toInt();
const bool hasPath = context->hasVariable("path");

const QVariantMap visible = context->variables();   // базовые + собственные
const QVariantMap own = context->ownVariables();    // только собственные
const QStringList names = context->variableNames();

// Удаляются только собственные переменные контекста.
const bool removed = context->removeVariable("count");
```

Правила:

- имя переменной — произвольная строка; точки допустимы (`wal.checkInterval`);
- `variable()` не создаёт переменную, а лишь возвращает значение или
  `defaultValue`; для документа-обёртки `DocumentWidget::variable()` создаёт
  переменную с дефолтом при отсутствии;
- `variables()` возвращает видимые переменные, `ownVariables()` — только
  собственные;
- `setVariable()` возвращает `false` в режиме `ReadOnly`;
- mime-тип переменной — отдельное значение: `setVariableMimeType()` /
  `variableMimeType()`. У переменной может быть несколько mime-типов:
  `setVariableMimeTypes()` / `variableMimeTypes()` (в контексте они хранятся
  строкой через запятую). Mime-типы не влияют на хранение `QVariant`, но
  используются командами и диалогами для выбора редактора.

### Mime-типы переменных

Основные значения:

| Mime-тип | Назначение |
|---|---|
| `text/plain` | обычный текст |
| `text/x-multiline` | многострочный текст |
| `text/x-file-path` | путь к файлу |
| `text/x-directory-path` | путь к каталогу |
| `application/x-boolean` | флаг |
| `application/x-integer` | целое |
| `application/x-number` | число |
| `application/x-color` | цвет |
| `application/json`, `application/xml`, `text/x-ini` | структурированные данные |
| `application/x-mp-shared` | переменную можно передать в контекст создаваемого документа |
| `application/x-mp-context-variable` | значение свойства можно передать в контекст команды |

`application/x-mp-shared` не делает переменную видимой сама по себе: при
создании документа `WidgetZoneCommand` копирует в контекст-создатель только
переменные с этим mime-типом. В SystemRouter, чтобы свойство узла дошло до
команды и затем до созданного документа, ему нужны одновременно
`application/x-mp-context-variable` и `application/x-mp-shared`.

Mime-тип может быть списком; в контексте он хранится строкой через запятую,
поэтому для списка используйте `setVariableMimeTypes()` / `variableMimeTypes()`.
Не рассчитывайте на точное равенство строки, если проверяете отдельный токен:
разбирайте список.

## 4. События

```cpp
context->fireEvent("document.save.complete");
```

- `fireEvent(name)` испускает `eventFired(name)`; на него подписываются
  документы и другие заинтересованные объекты.
- `CommandContext::documentSaveCompleteEvent()` — имя
  `document.save.complete`, отправляется документом после успешного сохранения.
- `CommandContext::variablesBatchCompleteEvent()` — имя
  `variables.batch.complete`, отправляется после пакетного изменения.

Пакетное изменение:

```cpp
context->beginVariablesBatch();
context->setVariable("a", 1);
context->setVariable("b", 2);
context->endVariablesBatch();
// отправлено eventFired("variables.batch.complete"),
// changedVariables() содержит {"a", "b"} до завершения пакета
```

Во время пакета отдельные `variableChanged()` не рассылаются. Это удобно,
когда несколько переменных должны обновиться атомарно.

## 5. Контексты документов

Для каждого контекста существует ленивый дочерний контекст документов:

```cpp
auto docs = context->documentsContext();
auto documentContext = context->createDocumentContext("notes");
auto existing = context->documentContext("notes");
```

- Контекст документа имеет вид `{documents}.{documentId}`.
- Если документ создан документом, полный путь получается вложенным:
  `.documents.{creator}.documents.{id}`.
- `isDocumentContext()` и `documentId()` позволяют определить, является ли
  контекст контекстом документа.
- `owningDocumentContext()` возвращает ближайший документ-контекст. Это
  используется командами и панелями, чтобы понять, из какого документа
  пришёл вызов.

Сигналы в контексте документов:

| Сигнал | Когда возникает |
|---|---|
| `documentAttached(id)` | в контексте документов появился новый документ |
| `documentActivated(id)` | документ стал активным |
| `documentDeactivated()` | активный документ перестал быть активным |
| `documentInvoked(id)` | существующий документ был вызван повторно |

## 6. Время жизни и очистка

- Контексты хранятся через `std::shared_ptr`; дерево не является владельцем
  документов.
- `pruneDeadContexts()` удаляет из реестров записи, чьи владельцы уже
  уничтожены, и возвращает количество удалённых.
- `CommandController::init()` запускает фоновую очистку. Период задаётся
  переменной `command.context.cleanupIntervalMs` (по умолчанию 30000 мс).
- Если создаёте временный контекст, держите его в `shared_ptr` до завершения
  асинхронной операции; иначе он может быть удалён очисткой.

## 7. Практические правила

1. Не пишите в чужие контексты напрямую, если можно отправить событие или
   изменить свою переменную.
2. Для команды используйте `context->variable("name", default)`, а не
   глобальные переменные.
3. Проверяйте `setVariable()` в контекстах, которые могут быть `ReadOnly`.
4. Для временных вычислений создавайте дочерний контекст, а не меняйте
   глобальный.
5. Не храните `CommandContext*` без `shared_ptr`.
6. При добавлении нового mime-типа обновите и таблицу редакторов, и места, где
   проверяются токены mime-типов.
7. Буферы передаются по ссылке: не изменяйте общий буфер, если это не входит в
   задачу. Для независимой работы используйте `copyBuffer()` или
   `ContextBuffer::clone()`.

## 8. Буферы контекста

`CommandContext` хранит и именованные буферы — `ContextBuffer`
(`src/Libs/Engine/scripting/command_context/context_buffer.h/.cpp`). Переменная
несёт небольшое значение `QVariant`, а буфер — самостоятельное содержимое
(текст) с mime-типами и набором курсоров, рассчитанное на большие объёмы.

- `setBuffer(name, shared_ptr<ContextBuffer>)`, `buffer(name)`,
  `hasBuffer()`, `removeBuffer()` — как у переменных; `bufferNames()` и
  `ownBufferNames()` показывают видимые и собственные имена.
- Третьим параметром `setBuffer` можно выбрать хранилище буфера:
  `BufferStorage::Default` (по настройке `database.types.text_editor.buffer.storage`),
  `Database` или `Temporary`. По умолчанию страницы выгружаются в общую базу
  `text_editor`; при `Temporary` остаётся временный файл. Явный выбор
  действует и для буфера, созданного командой `buffer action=create`.
- Буферы передаются **по ссылке**: `buffer()` возвращает тот же `shared_ptr`,
  поэтому правка видна всем контекстам-владельцам. Независимую копию создаёт
  `copyBuffer(from, to)` (или `ContextBuffer::clone()`); если собственный
  буфер `to` уже есть, он обновляется на месте (`assignFrom`) — ссылки
  владельцев и подключённые редакторы сохраняются, а данные копии независимы
  от источника.
- Отношение к базовому контексту задаёт тот же `VariablesMode`: `Lazy`,
  `Mutable`, `ReadOnly`, `Atomic`. В `Atomic` при переключении буферы
  копируются, как и переменные.
- Mime-типы хранятся в самом буфере (`ContextBuffer::mimeTypes()`), поэтому
  дочерний контекст может изменить их для всех владельцев:
  `setBufferMimeTypes()`, `bufferMimeTypes()`, `bufferMimeType()`.
- Курсоры и правки выполняются сразу для всех курсоров набора:
  `setCursors()`, `addCursor()`, `removeCursorAtLine()`, `clearCursors()`,
  `moveCursorsToLineStart()/ToLineEnd()/To()/By()`, `selectAll()`,
  `insertText()`, `deleteSelection()`, `deleteAtCursors()`, `replaceRange()`.
  На одной строке — не больше одного курсора; курсор есть всегда.
- Чтение идёт относительно курсоров: `selectionSize()`, `selectionText()`,
  `selectionLines()` (нативно `QStringList`), `selectionTexts()`,
  `copySelectionTo()`. `text()` и `lines()` читают буфер целиком.
- Данные хранит `PagedDocumentBuffer`, поэтому файл не читается целиком:
  `loadFile()/saveFile()` работают через индекс строк, а изменённые страницы
  при необходимости выгружаются в `IPagedSpillStore` — по умолчанию в базу
  `text_editor`, без неё — во временный файл. Внешнее хранилище переживает
  `reset()`/`clear()`, поэтому перечитывание файла не теряет кеш.
- Доступ к содержимому — **один писатель, много читателей**:
  `requestWriteAccess(owner)`, `releaseWriteAccess(owner)`,
  `hasWriteAccess(owner)`, `isWriteAccessFree()`, `writeAccessOwner()`.
  Писатель меняет общий `PagedDocumentBuffer` и вызывает `notifyChanged()`;
  `revision()` и наблюдатели (`IPagedTextBufferObserver`) сообщают читателям
  об изменениях. Как только писатель освободил доступ, его может запросить
  любой другой редактор или команда.
- `ContextBuffer` реализует `IPagedTextBuffer`
  (`src/Libs/DataStream/paged_text/i_paged_text_buffer.h`), поэтому
  `PagedTextEditor` работает с буфером через абстрактный интерфейс и ничего не
  знает о `CommandContext`. `PagedTextDocument` при привязке контекста ищет
  буфер `data` и передаёт его редактору: первый документ становится писателем,
  остальные подключаются только для чтения. Подробнее —
  [Виртуальный редактор](../editor/README.md#редактор-на-общем-буфере).

```cpp
auto buffer = std::make_shared<ContextBuffer>(QStringLiteral("first\nsecond"));
context->setBuffer("doc", buffer);
buffer->setCursors({ ContextBufferCursor::selection(0, 0, 1, 6) });
const int size = buffer->selectionSize();

// Копия независима, а buffer() отдаёт тот же shared_ptr.
context->copyBuffer("doc", "backup");
auto shared = context->buffer("doc");

// Эксклюзивный доступ писателя; читатели получают уведомления.
buffer->requestWriteAccess(editor);
buffer->releaseWriteAccess(editor);
```

Буферы меняются вместе с контекстом: `bufferChanged(contextName, bufferName)`
приходит при создании, замене, удалении буфера и смене mime-типов. Правка
содержимого — это изменение общей сущности, а не запись в контекст, поэтому
отдельного сигнала у неё нет; о ней сообщают `revision()` и наблюдатели буфера.

### Команды TextEditorModule

Работу с буферами из консоли и скриптов дают команды
`src/Content/TextEditorModule/commands/`:

| Команда | Назначение |
|---|---|
| `buffer` | создать/удалить/перечислить буферы, `copy`, `share`, `load`, `save`, `clear`, `set-text`, `set-mime` |
| `buffer-cursor` | `set`, `add`, `remove`, `clear`, `list`, `line-start`, `line-end`, `to`, `by`, `select-all` |
| `buffer-edit` | `insert`, `replace`, `delete`, `backspace`, `replace-range`, `append` |
| `buffer-read` | `text`, `lines`, `size`, `into` (в другой буфер) |

Рабочий контекст задаёт параметр `context` (namespace), по умолчанию —
вызывающая сторона. `buffer action=share` передаёт буфер по ссылке в
`target-context`, `buffer action=copy` создаёт независимую копию.

Команды, меняющие содержимое (`set-text`, `clear`, `buffer-edit`,
`buffer-read action=into`), получают доступ писателя на время вызова. Если
буфер занят редактором-писателем, команда сообщает об этом и ничего не меняет;
после `releaseWriteAccess` правка снова доступна.

## См. также

- [Документы](../documents/README.md)
- [Команды консоли](../console/README.md)
- [Узлы SystemRouter](../system-router/nodes.md)
