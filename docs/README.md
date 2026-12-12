# Документация RedComplex

Здесь собраны практические правила работы с основными подсистемами RedComplex:
контекстами команд, документами, консолью, системным маршрутизатором и
взаимодействием инструментов с видами.

Документация описывает текущее поведение кода, а не только желаемое. Если
поведение меняется, соответствующий раздел нужно обновлять вместе с кодом.

## Разделы

| Раздел | Что описывает |
|---|---|
| [Контексты](contexts/README.md) | дерево `CommandContext`, режимы переменных, буферы, mime-типы, события, время жизни |
| [Interaction](interaction/README.md) | инструменты и виды: цепочка контроллеров, `ToolBox`, приоритеты, drag/жесты, DnD, пикинг |
| [Документы](documents/README.md) | создание документов и панелей, контексты документов, `DocumentWidget`, зоны, метаданные |
| [Виртуальный редактор](editor/README.md) | большие файлы: кеш страниц в базе, undo/redo и автовосстановление, режим чтения, поиск/замена, сворачиваемые блоки, буферы контекста |
| [Подсветка и text chunks](highlighting/README.md) | цвета в теме, простые правила языков и блоки `start/end`, встроенные обработчики Markdown/HTML, `LanguageService` и пользовательские варианты |
| [Консоль](console/README.md) | синтаксис команд, контекст команды, `ICommand`, регистрация и вывод |
| [Команды консоли](console/commands.md) | встроенные команды, параметры и примеры |
| [Резервное копирование БД](database-backup/README.md) | копии файлов баз из реестра `DatabasesService`, восстановление, страховочные копии |
| [Типы баз данных](database-types/README.md) | типы (схема, шифрование, WAL) и реестр баз: путь, создание, копирование, удаление |
| [Профили](profiles/README.md) | каталог настроек пользователя, профиль `default`, инициализация из `bootstrap.yaml`, доступ к базам |
| [Метрики](metrics/README.md) | OTLP-экспорт из `Libs/Diag`, коллектор OpenTelemetry и Prometheus |
| [Идентичность](identity/README.md) | seed-фраза, ключи, карточка пользователя и шифрование сообщений без серверов |
| [Сеть и совместная работа](networking/README.md) | ADR: GNS, границы `Libs/Net`, контракт транспорта, рукопожатие, игры и серверы |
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

- `src/Libs/Engine/scripting/` — контексты, команды, парсер.
- `src/Libs/DocumentsUI/ui/` — `Application`, `MainWindow`, `DocumentWidget`, панели; библиотека `RedComplexDocumentsUI` зависит от `RedComplexEngine`, а не наоборот.
- `src/Libs/BaseWidgets/tree_view/` — общие классы узлов дерева, ленивое дерево (`lazy_load/`) и пошаговое дерево уровня (`drill_down/`).
- `src/Content/DatabaseModule/` — доступ к SQLite/SQLCipher и резервное копирование.
- `src/Content/DirectoryExplorerModule/` — двухпанельный проводник: адреса `file`/`lan`/`zip`/`http`, источники, `DrillDownTree`, `BreadCrumbsTree`, документ и команда.
- `src/Content/FetchApiModule/` — REST-запросы: модель, сервис, документ и команда.
- `src/Content/SystemRouter/` — маршрутизатор, узлы, команды и блоки.
- `src/Content/ConsoleModule/` — консольные команды `help` и `echo`.
