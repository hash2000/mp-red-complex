# Документация RedComplex

Здесь собраны практические правила работы с основными подсистемами RedComplex:
контекстами команд, документами, консолью, системным маршрутизатором и
взаимодействием инструментов с видами.

Документация описывает текущее поведение кода, а не только желаемое. Если
поведение меняется, соответствующий раздел нужно обновлять вместе с кодом.

## Разделы

| Раздел | Что описывает |
|---|---|
| [Разработка](development/README.md) | сквозные правила и маршрут: соглашения о коде, архитектура, каталог компонентов, upkeep корневого `AGENTS.md` |
| [Контексты](contexts/README.md) | дерево `CommandContext`, режимы переменных, буферы, mime-типы, события, время жизни |
| [Interaction](interaction/README.md) | инструменты и виды: цепочка контроллеров, `ToolBox`, приоритеты, drag/жесты, DnD, пикинг |
| [Board](board/README.md) | оффлайн-доска: карточки, подписи, связи, выделение, панорама/зум, undo/redo, документ и сохранение в базу/буфер |
| [Лента (Feed)](feed/README.md) | лента из карточек: запись, стиль карточки, блоки markdown, история и глубина, раскладка и тема |
| [Документы](documents/README.md) | создание документов и панелей, контексты документов, `DocumentWidget`, зоны, метаданные |
| [Виртуальный редактор](editor/README.md) | большие файлы: кеш страниц в базе, undo/redo и автовосстановление, режим чтения, поиск/замена, сворачиваемые блоки, буферы контекста |
| [Подсветка и text chunks](highlighting/README.md) | цвета в теме, простые правила языков и блоки `start/end`, встроенные обработчики Markdown/HTML, `LanguageService` и пользовательские варианты |
| [Консоль](console/README.md) | синтаксис команд, контекст команды, `ICommand`, регистрация и вывод |
| [Команды консоли](console/commands.md) | встроенные команды, параметры и примеры |
| [Резервное копирование БД](database-backup/README.md) | копии файлов баз из реестра `DatabasesService`, восстановление, страховочные копии |
| [Просмотр баз данных](database-query/README.md) | документ `database-query`: SQL-редактор, открытые базы, таблица результата со схемой из `SQLiteSchemaReader` |
| [Типы баз данных](database-types/README.md) | типы (схема, шифрование, WAL) и реестр баз: путь, создание, копирование, удаление |
| [Профили](profiles/README.md) | каталог настроек пользователя, профиль `default`, инициализация из `bootstrap.yaml`, доступ к базам |
| [Метрики](metrics/README.md) | OTLP-экспорт из `Libs/Diag`, коллектор OpenTelemetry и Prometheus, сводка `redcomplex.collab.*` и секция `extra.collab` в архиве диагностики |
| [Идентичность](identity/README.md) | seed-фраза, ключи, карточка пользователя и шифрование сообщений без серверов |
| [Сеть и совместная работа](networking/README.md) | ADR: GNS, границы `Libs/Net`, контракт транспорта, рукопожатие, игры и серверы; дополнение 2026-12-16 по сервисам, ролям, инвайтам, TOFU и чату |
| [Серверы и сервисы](collab-servers/README.md) | сетевая совместная работа: режим сети и независимое discovery (`collab.discovery=false`), каталог и сервисы, покарточные права и `relay-tree`, выборы с кворумом и hot/cold/transfer/handback, приглашения `collab-invites`, NAT/ICE, headless `CollabRoom` (GNS и TCP/TLS), chat sync протокол с `serverSeq`, метрики/диагностика и фактический статус шагов 1–24 |
| [Мобильный чат](mobile-chat/README.md) | Android chat-only клиент `RedComplexChatAndroid`: границы `cross-platform`/`desktop-only`/`mobile-like`, идентичность и SQLCipher без desktop `default`, outbox и транзакционный курсор, lifecycle/reconnect без polling, сборка APK/AAB, проверка графа зависимостей и статус проверок |
| [Параметры запуска](launch/README.md) | тема и yaml-приложение из командной строки, полный и проверочный сброс конфигурации |
| [Проводник](directory-explorer/README.md) | две панели, поиск по ФС, подсветка и результаты, активация файлов, операции через `BackgroundTaskRegistry`, корзина |
| [FetchApi](fetch-api/README.md) | REST-запросы: модель, сервис, контекст, документ, TLS и ошибки |
| [SystemRouter](system-router/README.md) | устройство модуля, таблицы, сервисы и точки интеграции |
| [Узлы SystemRouter](system-router/nodes.md) | `nodes`, свойства, mime-типы, настройка через UI |
| [Скрипты SystemRouter](system-router/scripts.md) | скрипты в свойствах, подстановка параметров, контекстные переменные |
| [Релизы](releases/README.md) | локальная сборка релизного архива, проверка и публикация в GitHub Releases |
| [Внешний вид](appearance/README.md) | стиль Fusion, палитра и шрифт; почему тема отличалась на разных машинах |

## Быстрый старт

Открыть документ из консоли:

```text
documents action=create, target=system-router, id=router
```

Посмотреть доступные команды:

```text
help
```

Посмотреть узлы SystemRouter:

```text
system-router-routes
```

## Соглашения

- Команды и контексты — это **связующая шина** между модулями. Модули не должны
  обращаться к чужим виджетам напрямую, если можно обменяться контекстом.
- Состояние документа хранится в переменных его контекста, а не в глобальных
  синглтонах.
- Для ошибок и предупреждений используется `printError()` / `printWarning()`;
  диалоги допустимы только для вопросов пользователю (выбор файла, подтверждение
  удаления и т. п.).
- Любое изменение схемы БД оформляется миграцией в
  `src/Configurations/database_types/migrations/<тип>/` и добавляется в
  `src/Configurations/bootstrap.yaml` (`database-types.items`).

## Исходники

- `src/Libs/EngineAbstractions/scripting/` (кроссплатформенное ядро) и desktop `src/Libs/Engine/scripting/` — контексты, команды, парсер.
- `src/Libs/DocumentsUI/ui/` — `Application`, `MainWindow`, `DocumentWidget`, панели; библиотека `RedComplexDocumentsUI` зависит от `RedComplexEngine`, а не наоборот.
- `src/Libs/BaseWidgets/tree_view/` — общие классы узлов дерева, ленивое дерево (`lazy_load/`) и пошаговое дерево уровня (`drill_down/`).
- `src/Libs/Board/` — оффлайн-доска: модель карточек/заголовков/линий/связей, вид с панорамой, зумом и редактированием, JSON-сериализация; управление объектами идёт через `Libs/Interaction`.
- `src/Libs/CollabNet/` (`RedComplexCollabNet`) — cross-platform `CollabNetworkService` поверх выбираемого транспорта (`GnsPeerTransport` по умолчанию на desktop, `TcpPeerTransport` в TCP-режиме или через фабрику) и общего `CollabE2ESession`; связывание с `UsersService` (транспорт, карточка и `UsersCollabCrypto`) задаётся в точке композиции `ServicesFactory` (`src/Executable/RedComplexLauncher/services.cpp`); отдельного частичного `.cpp` в модуле больше нет.
- `src/Content/CollabModule/` — сервисы и каталог (`CollabHostService` с авторитетом/резервом/`relay-tree`, база `collab` в SQLCipher), документы «Сеть», «Сервисы», «Сервис», «Лобби», «Приглашения» (`collab-invites`) и сервисные чат/доска; чистый UI чата живёт в `src/Libs/ChatWidgets/` (`RedComplexChatWidgets`); автономный headless-сервер `CollabRoom.exe` живёт в `src/Servers/CollabRoom/` (GNS или TCP/TLS `--transport tcp`), общие QtCore-ядра (`RoomBoardRules`, `CollabRoomCore`, `FanoutRouter`, `CollabE2ESession`, `BoardCrdtState`, `ChatJournal`, кодеки `ChatSyncMessages`) — в `src/Libs/Collab/`.
- `src/Content/DatabaseModule/` — доступ к SQLite/SQLCipher, резервное копирование и документ просмотра запросов `database-query`.
- `src/Content/DirectoryExplorerModule/` — двухпанельный проводник: адреса `file`/`lan`/`zip`/`http`, источники, `DrillDownTree`, `BreadCrumbsTree`, документ и команда.
- `src/Content/FetchApiModule/` — REST-запросы: модель, сервис, документ и команда.
- `src/Content/SystemRouter/` — маршрутизатор, узлы, команды и блоки.
- `src/Content/ConsoleModule/` — консольные команды `help` и `echo`.
