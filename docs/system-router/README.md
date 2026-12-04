# SystemRouter

`SystemRouter` — модуль системного маршрутизатора: дерево узлов, привязка
команд к узлам и выполнение скриптов.

Каталог модуля: `src/Content/SystemRouter/`.

## 1. Состав модуля

| Часть | Назначение |
|---|---|
| `models/` | `SystemRouterDataNode`, mime-типы, сборка скриптов (`SystemRouterScript`) |
| `data_providers/` | доступ к таблице `nodes` и её свойствам |
| `services/` | `SystemRouterService` |
| `documents/` | дерево, свойства узла, просмотр узла, выполнение скриптов |
| `widgets/` | `SystemRouterTreeWidget`, диалог выбора скрипта |
| `commands/` | консольные команды модуля |
| `tests/` | `TestSystemRouter`, `TestSystemRouterDb` |

## 2. Хранилище

Тип базы: `system_router`. База по умолчанию называется так же —
`system_router`, файл `data/system_router.db` профиля. Баз этого типа может
быть несколько: их список хранится в `<path.profile>/databases.yaml`, а
выбранная база открывается в дереве. Таблицы типа:

```sql
nodes (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    parent_id INTEGER REFERENCES nodes(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    expanded INTEGER NOT NULL DEFAULT 0
)

nodes_properties (
    source_id INTEGER NOT NULL REFERENCES nodes(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    value TEXT,
    PRIMARY KEY (source_id, name)
)

nodes_properties_mime_types (
    source_id INTEGER NOT NULL,
    property_name TEXT NOT NULL,
    name TEXT NOT NULL,
    PRIMARY KEY (source_id, property_name, name)
)
```

Миграция: `src/Configurations/database_types/migrations/system_router/`.

- `20261128090000` — актуальная схема целиком: `nodes`, `nodes_properties`,
  `nodes_properties_mime_types`.

Истории миграций нет: выпусков программы ещё не было, поэтому одна миграция
создаёт сразу самую новую схему, а откат (`-down.sql`) удаляет все таблицы
типа. Если используется существующий профиль, в его `bootstrap.yaml` должно
быть имя `system_router` (`database-types.items`), а в
`database_types/system_router.yaml` — эта миграция.

## 3. Узлы

Подробно: [nodes.md](nodes.md).

Кратко:

- узел — запись `nodes`; имя уникально среди соседей без учёта регистра;
- свойства узла хранятся построчно в `nodes_properties` (значение) и
  `nodes_properties_mime_types` (mime-типы);
- значение любого свойства лежит текстом прямо в `nodes_properties.value`;
- свойство-команда (`application/x-mp-command`) хранит свой текст скрипта:
  отдельных записей команд и блоков нет.

Провайдер узлов — `SystemRouterDataProviderDb`; он создаёт
`SystemRouterDataNode`. Значения свойств читает и пишет
`LazyNodesDataProviderDb` — всегда текстом, без ссылок на другие таблицы.

## 4. Дерево

`SystemRouterTreeDocument` содержит строку выбора базы и
`SystemRouterTreeWidget` — наследник `LazyTreeWidget`/`LazyTreeView`.

Над деревом:

- комбо `SystemRouterDatabaseCombo` — базы типа `system_router`; при выборе
  дерево перечитывается из выбранной базы;
- кнопка `SystemRouterManageDatabases` («Управление базами маршрутизации») —
  открывает документ-синглтон `system-router-databases`.

Выбранная база хранится в переменной контекста документа `database`.

Возможности дерева:

- добавление, переименование, удаление, перемещение узлов;
- контекстное меню «Просмотр…» и «Свойства…»;
- двойной щелчок (или Enter):
  - есть команды — диалог `SystemRouterScriptDialog` с кнопками «Запуск» и
    «Просмотр» (показывается и для одной команды);
  - команд нет — документ просмотра узла; он открывается и у узла без
    параметров (только заголовок), чтобы активация не выглядела как «ничего не
    произошло»;
  - дерево при активации не разворачивается: для этого стрелка и клавиатура;
- выбор узла сохраняется в переменной контекста `selectedNodeId`.

Перетаскивание выполняет `LazyTreeView::moveNode()`: сначала сохраняется новый
`parent_id`, затем строка переносится в модели. Перемещение внутрь собственного
поддерева запрещено.

## 5. Свойства узла

`SystemRouterNodePropertiesDocument` показывает свойства выбранного узла в
`PropertiesListWidget`:

- добавить/удалить свойство;
- изменить набор mime-типов;
- изменить значение;
- открыть text-editor со скриптом команды.

Изменения сохраняются сразу, отдельной кнопки «Сохранить» нет.

Кнопкой показывается только свойство-команда (`application/x-mp-command`): по
нажатию открывается text-editor со скриптом команды. Остальные свойства
редактируются обычным редактором значения по mime-типу.

## 6. Просмотр узла

`SystemRouterNodeViewDocument` (`system-router-node-view`) показывает
параметры узла **только для чтения**:

- заголовок: глиф узла (h3), название узла (h3) и идентификатор (h4);
- заголовок и параметры образуют одну прокручиваемую колонку; параметры
  отсортированы по имени и выровнены по левому верхнему краю;
- вертикальная прокрутка находится у правого края документа, за пределами
  колонки чтения;
- ширина колонки ограничена и центрирована, как на сайтах для чтения: предел
  и отступы задаёт тема в `assets/themes/{тема}/reading.yaml`
  (`content.maxWidth`, `content.top/right/bottom/left`), значения по
  умолчанию — 800 px и 16 сверху/снизу, 24 слева/справа;
- каждый параметр — блок: название (h3) и рядом маленькие значки копирования
  имени и значения, под названием — виджет значения (h4);
- вид значения выбирается по mime-типу (текст, число, флаг, цвет,
  изображение, JSON/XML/INI, многострочный текст; значение свойства-команды —
  текст скрипта);
- `application/x-mp-secret` — параметр виден, значение скрыто и не копируется;
- `application/x-mp-hidden` — параметр не показывается вовсе;
- `application/x-mp-collapsed` — блок параметра свёрнут, `application/x-mp-expanded` —
  развёрнут; без пометок параметр развёрнут;
- свойство глифа (`glyph`/`icon`) не показывается.

Вид задаётся темой в `assets/themes/{тема}/stylesheets/system-router.qss`
(размеры h3/h4, цвета, значки копирования, виджеты значений); в коде —
только `objectName`. Ширина и отступы колонки чтения — поля раскладки, поэтому
они живут в отдельном файле темы `assets/themes/{тема}/reading.yaml`
(`ReadingLayoutTheme`), а не в QSS.

Документ открывается при активации любого узла (у узла без параметров — только
заголовок), кнопкой «Просмотр» в диалоге скриптов и пунктом «Просмотр…»
контекстного меню дерева. Узел хранится в переменной контекста `nodeId`,
поэтому просмотр обновляется при изменении узла в «Свойствах…». Подробнее —
[nodes.md](nodes.md), раздел 10.

## 7. Скрипты

Подробно: [scripts.md](scripts.md).

- `application/x-mp-command` — текст скрипта команды; имя свойства используется
  как название скрипта в интерфейсе;
- `application/x-mp-command-parameter` — значение для `{{имя}}` в тексте
  скрипта: переносится в контекст выполнения;
- `application/x-mp-context-variable` — переменная, передаваемая в
  `CommandContext` при выполнении (тоже участвует в подстановке `{{имя}}`);
- `application/x-mp-context-variable-source` — значение свойства — имя
  переменной контекста; в контекст выполнения попадает её значение;
- `application/x-mp-shared` — разрешает передать переменную в контекст
  создаваемого документа;
- `application/x-mp-secret` — значение не показывается в просмотре узла;
- `application/x-mp-hidden` — параметр не показывается в просмотре узла;
- `application/x-mp-collapsed` / `application/x-mp-expanded` — блок параметра
  в просмотре узла свёрнут или развёрнут (по умолчанию развёрнут).

## 8. Скрипты в свойствах

Скрипт команды — это значение свойства узла с mime-типом
`application/x-mp-command`. Никаких отдельных записей нет: текст лежит в
`nodes_properties.value` вместе с остальными значениями.

```sql
-- nodes_properties:            authorize | authorize url={{first-url}}
-- nodes_properties_mime_types: (authorize, application/x-mp-command)
```

Сборка скриптов — `SystemRouterScript`
(`models/system_router_script.*`): `forNode()` собирает preview-скрипты узла,
`execute()` переносит параметры узла в контекст выполнения и запускает скрипт
через `CommandProcessor`. Подстановку `{{имя}}` выполняет `CommandProcessor` —
одна на все команды приложения
(см. [Консоль и команды](../console/README.md#подстановка-значений-переменных)).
Скрипт из text-editor сохраняется прямо в значение свойства.

## 9. Консольные команды

```text
system-router-routes
system-router-save-node context=<namespace>
```

- `system-router-routes` — таблица всех `nodes` с их свойствами.
- `system-router-save-node` — диалог сохранения состояния документа в узел:
  слева на всю высоту дерево узлов (выбор базы,
  создание/удаление/переименование), справа сверху глиф узла, ниже переменные
  контекста документа (по умолчанию отмечены параметры восстановления из
  метаданных типа, остальные можно отметить вручную) и текущие параметры
  выбранного узла. В узел записываются отмеченные переменные, глиф и команда
  `documents action=create, target=<класс документа>`; mime-тип
  `application/x-mp-context-variable` получают только параметры
  восстановления (`IDocumentMetadata::restoreVariables()`), поэтому запуск
  узла открывает виджет с нужными параметрами. Параметр `context` — namespace
  контекста документа, по умолчанию вызывающая сторона. Команду вызывает
  кнопка «Сохранить узел» панели свойств (см.
  [Документы](../documents/README.md#сохранение-состояния-в-узел-systemrouter)).

## 10. Интеграция

- `SystemRouterService` — операции над узлами и выбор базы (`setDatabase`);
- `SystemRouterDataProviderDb` — доступ к выбранной базе;
- `SystemRouterDatabasesDocument` / `SystemRouterDatabasesWidget` — документ и
  панель управления базами типа `system_router`;
- `WidgetsBuilder` регистрирует `system-router`,
  `system-router-databases`, `system-router-node-properties`,
  `system-router-node-view` и `text-editor`;
- `ApplicationController` регистрирует команды модуля.

## 11. Управление базами

Документ `system-router-databases` (синглтон) показывает базы типа
`system_router`: имя, путь к файлу и состояние. Открывается кнопкой «Базы»
рядом с комбо или командой:

```text
documents action=create, target=system-router-databases
```

Доступны действия:

| Действие | Что делает |
|---|---|
| «Создать» | новая пустая база со схемой типа; путь можно не указывать |
| «Копировать» | копия выбранной базы вместе с данными |
| «Удалить» | удаляет базу из реестра и её файл (база по умолчанию защищена) |
| «Обновить» | перечитывает реестр |

Путь может быть пустым (`data/<имя>.db`), относительным (от каталога `data`)
или абсолютным. Создание и копирование сразу применяют миграции типа.

## 12. См. также

- [Узлы](nodes.md)
- [Скрипты](scripts.md)
- [Документы](../documents/README.md)
- [Контексты](../contexts/README.md)
- [Команды консоли](../console/commands.md)
