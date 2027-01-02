# RedComplex — нормативное ядро разработки

Это точка входа для человека и агента, который меняет репозиторий. Здесь собраны обязательные правила и маршрут к владельцам подробностей. Сначала прочитайте релевантный раздел этого файла, затем откройте документ из карты в конце.

RedComplex — не игра, а C++20/Qt6 multiapp с модульной архитектурой и акцентом на расширяемость: общие библиотеки, движок, оболочка документов и подключаемые прикладные модули. Эталонная локаль — русская (`ru`); комментарии и документация предпочтительно на русском.

## 1. Сборка, запуск и тесты

### Требования и сборка

- CMake 4.1+, компилятор с C++20 (MSVC или GCC), vcpkg для зависимостей.
- Сборка с toolchain vcpkg:

```powershell
cmake -B build -S . -DCMAKE_TOOLCHAIN_FILE=[vcpkg-root]/scripts/buildsystems/vcpkg.cmake
cmake --build build --parallel
cmake --build build --target RedComplexLauncher
```

Штатная конфигурация `x64-Clang-Debug` собирается `clang-cl`. Локальный VS-профиль (`CMakeSettings.json`, не коммитится) и `build/reconfigure-build.ps1` задают компилятор для C и C++. После смены компилятора кэш CMake переиспользовать нельзя — каталог конфигурируется заново:

```powershell
cmake -B build/x64-Clang-Debug -S . -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER="<VS>/VC/Tools/Llvm/x64/bin/clang-cl.exe" -DCMAKE_CXX_COMPILER="<VS>/VC/Tools/Llvm/x64/bin/clang-cl.exe" -DVCPKG_TARGET_TRIPLET=x64-windows -DCMAKE_TOOLCHAIN_FILE=[vcpkg-root]/scripts/buildsystems/vcpkg.cmake
```

Запуск: `./build/{Configuration}/RedComplexLauncher`, например `./build/x64-Clang-Debug/RedComplexLauncher`.

### `QT_PLUGIN_PATH` обязателен

Без него Qt-приложение и тесты на Windows падают с `Could not find the Qt platform plugin "windows"`. Не запускайте `ctest` или тестовые `.exe` напрямую без этого пути. Штатные `scripts\run-tests.ps1` и `scripts\run-test.ps1` вызывают `Initialize-RedComplexTestEnvironment`, проверяют platform plugins и задают путь текущей сборки, заменяя неверный унаследованный путь.

Пути к плагинам:

- Debug: `build\x64-Clang-Debug\vcpkg_installed\x64-windows\debug\Qt6\plugins`
- Release: `build\x64-Clang-Release\vcpkg_installed\x64-windows\Qt6\plugins`

Ручной `ctest` — задать переменную в той же сессии PowerShell:

```powershell
$env:QT_PLUGIN_PATH = (Resolve-Path 'build\x64-Clang-Debug\vcpkg_installed\x64-windows\debug\Qt6\plugins').Path
ctest --test-dir build\x64-Clang-Debug --output-on-failure
```

### Тесты

```powershell
# Все тесты: сборка + запуск, QT_PLUGIN_PATH выставляется автоматически.
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run-tests.ps1

# Один набор (например, interaction).
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run-tests.ps1 -Suite interaction

# Уже собранный набор, без пересборки.
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run-tests.ps1 -Suite interaction -NoBuild

# Один тестовый исполняемый файл.
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\run-test.ps1 TestInteraction
```

`-ExecutionPolicy Bypass` нужен, если PowerShell блокирует локальные `.ps1`. `run-tests.ps1` принимает `-Suite`, `-NoBuild`, `-BuildDirectory`, `-JUnit`, `-NoVsEnvironment`; `run-test.ps1` — позиционный `$Name`, `-NoBuild`, `-TestFunction`, `-ListFunctions`. Наборы описаны в `scripts\_common.ps1` (`Get-RedComplexTestSuites`), актуальный список — `scripts\list-tests.ps1`. Отдельной цели `RunTests` в `tests/CMakeLists.txt` нет: агрегат называется `run_tests`.

## 2. Обязательные правила кода

Полные формулировки, примеры и остальные соглашения — в [«Соглашениях о коде»](docs/development/style.md). Ниже — ядро, которое нужно соблюдать всегда; при расхождении с примером нормативен текст требований.

### Устройство кода

- Язык — C++20, Qt6 (Core, Gui, Widgets, OpenGLWidgets); общие зависимости — EnTT и ZLIB. Предпочитайте зависимости из vcpkg; `src/externals` — только то, чего там нет.
- Заголовки `.h` и реализация `.cpp`; защита заголовков — `#pragma once`. Реализация максимально в `.cpp`, заголовок содержит объявления; приватные детали скрывайте pimpl-классом `MyClass::Private` в `.cpp`.
- Порядок include: соответствующий заголовок (в `.cpp`), заголовки проекта, Qt, стандартная библиотека. Используйте forward declarations, чтобы не тянуть лишние включения в заголовки.
- Класс, обслуживающий только один класс, хранится в подкаталоге с именем обслуживаемого класса (например, `MainWindow` → `ui/main_window/new_document_dialog.*`). Ставший общим класс переносится в общий каталог своего слоя.
- Самостоятельный виджет модуля — `src/Content/{Module}/widgets/{name}.*`; он не знает о документе и его состоянии. Виджет-документ оборачивается в `DocumentWidget` в `src/Content/{Module}/documents/{name}.*`; обёртка ведёт путь, признак изменения, сохранение и реакцию на состояние.
- Любой виджет, созданный `MainWindow::createWidget` в любой зоне, считается документом: если фабрика вернула не `DocumentWidget`, его оборачивает `DocumentWidgetStub`. Он получает контекст `.documents.{id}` и участвует в общем дереве документов.
- Новый класс документа регистрируется в теме вместе с `WidgetsBuilder`: цвет и глиф вкладки добавляются в `src/Configurations/assets/themes/{тема}/documents.yaml` по полному имени класса **и** по `xtype`, в обе секции `tabs.colors` и `tabs.glyphs`. Это касается и панелей оболочки с вкладкой. Без записи вкладка получает цвет темы и глиф `📄` и теряется среди остальных.

### Именование

- Классы, интерфейсы и реализации — `PascalCase`: интерфейс с префиксом `I`, реализация с суффиксом `Impl`.
- Методы и функции — `camelCase`; константы — `kPascalCase`; файлы соответствуют имени класса (`app_controller.h/.cpp`).
- Поля `Private` при pimpl — без префикса, `camelCase`; поля класса без pimpl — `_camelCase`.

### Форматирование

- Два пробела, не табы; окончания строк CRLF; финальный перевод строки обязателен; хвостовые пробелы удаляются.
- Открывающая фигурная скобка функций и классов — на той же строке. Для циклов используйте постфиксные `x++`/`x--`, а не префиксные.

### Память, ошибки и Qt

- Эксклюзивное владение — `std::unique_ptr` + `std::make_unique`, разделяемое — `std::shared_ptr` + `std::make_shared`; pimpl через `std::unique_ptr<Private>`.
- Для nullable-результатов предпочитайте `std::optional<T>`; массивы передавайте через `std::span`; используйте range-based for с `const auto&` и structured bindings там, где это уместно.
- Исключения — экономно и от `std::exception`; ошибки логируйте через `qWarning()`/`qInfo()`; намеренно неиспользуемые параметры помечайте `Q_UNUSED()`.
- В `QObject`-производных классах используйте `Q_OBJECT`, сигналы/слоты для наблюдателей, `QPointer<T>` для указателей на QObject, способные стать невалидными, `override` для виртуальных методов и `QDir`/`QFileInfo` для файловых операций.
- Уровни логирования: `qDebug` — отладка, `qInfo` — общая информация, `qWarning` — некритические ошибки, `qCritical` — критические, `qFatal` — фатальные с прерыванием.

### Тесты

Тесты используют Qt Test Framework; каталоги и актуальный состав — в [каталоге компонентов](docs/development/components.md#ключевые-компоненты). Типовая структура: класс `TestMyClass : public QObject` с `Q_OBJECT`, слотами `init()`, `cleanup()` и тестовыми функциями; `QTEST_MAIN(TestMyClass)` и включаемый `.moc` в конце файла. Основные макросы — `QVERIFY(condition)`, `QCOMPARE(actual, expected)`, `QTEST_MAIN(TestClass)`. Проверяйте поведение, а не детали реализации, и добавляйте тест к изменяемому контракту.

## 3. Архитектурные инварианты

Полное описание потоков, API и ограничений — в [«Архитектуре»](docs/development/architecture.md). Эти инварианты нарушать нельзя; если изменение требует нового направления зависимости или исключения, сначала измените архитектурное решение и его документацию.

### Зависимости и границы

```text
RedComplexLauncher → Content/{Module} → Libs/DocumentsUI → Libs/Engine
                                                   ├─ Libs/Resources
                                                   ├─ Libs/Graphics
                                                   ├─ Libs/BaseWidgets
                                                   └─ Libs/Base
```

- Зависимости направлены только вниз. `Base`, `Resources` и `Graphics` не зависят от `Engine` и `Content`.
- `EngineAbstractions` (`Libs/EngineAbstractions`) — кроссплатформенное ядро команд/контекстов/парсера/сервисов (без `Resources`/Qt Widgets, работает и на Android). `RedComplexEngine` (`Libs/Engine`) — только desktop (`if(NOT ANDROID)`): профильные `options.yaml` (`ISystemOptionsPersistence`), bootstrap и команда `system`. Форматтеры `ConsoleTable`/`ConsoleJson` — в `Content/ConsoleModule/widgets/console`.
- Модуль предоставляет команды и сервисы, но не строит главное окно и не создаёт чужие сервисы. Не лезьте в чужой UI/сервисы напрямую: межмодульное взаимодействие — через `ServicesRegistry` (типы) и `CommandContext` (параметры и состояние), а не включения чужих реализаций.
- `RedComplexLauncher` — композиция и точка входа (`src/Executable/RedComplexLauncher`: `main.cpp`, `ApplicationController`, `ServicesFactory`). `Application` в `Libs/DocumentsUI` ведёт GUI-цикл и bootstrap. Отдельного `createMainFrame()` нет. Вторая точка входа — `RedComplexChatAndroid` (`src/Executable/RedComplexChatAndroid/`, Android APK/AAB): chat-only клиент без `MainWindow`/`DocumentsUI`/`Graphics`/`Board`/GNS (граф и правила — в [мобильном чате](docs/mobile-chat/README.md)).
- `DataFlow` — только спецификация: графы обработки ещё не исполняются. `ClassManager` применяет `content` только к `MainWindow` (`documents`/`bottombar`/`sidebar`); вложенный `content` произвольных виджетов пока не разбирается.

### Команды и контексты

- `CommandController` (`Libs/EngineAbstractions/scripting/`) — владелец `globalContext()`, `SystemOptionsRegistry` и `BackgroundTaskRegistry`; хранение профиля получает через `ISystemOptionsPersistence` (не знает о `Resources` и виджетах). UI-надстройка — `DocumentsUiController` в `DocumentsUI`: владеет `WidgetRegistry`, активным `MainWindow` и регистрирует UI-параметры.
- `CommandContext` — узел дерева контекстов; владение общее (`std::shared_ptr`), ссылки на детей слабые. Мёртвые контексты убирает очистка; владелец контекста держит сильную ссылку. `CommandContext::VariablesMode` (`Lazy`, `Mutable`, `ReadOnly`, `Atomic`) задаёт отношение переменных и буферов к базовому контексту и может меняться. Собственные переменные изолированы в любом режиме.
- Состояние хранится в переменных контекста; одно значение может иметь алиасы. Буферы — `std::shared_ptr<ContextBuffer>`, а не копии; `copyBuffer(from, to)` делает независимую копию. Буферы поддерживают одного писателя и многих читателей (`requestWriteAccess`/`releaseWriteAccess`); команды, меняющие содержимое, берут доступ писателя через `BufferWriteGuard` и отказывают, пока буфер занят. Связанный редактор владеет доступом; читатели курсора и чтения работают без него.
- `CommandProcessor` — реестр команд (`ICommand`), разбирает строку через `ParserCommand`, подставляет переменные контекста вызывающей стороны (`{{имя}}`), проверяет арность, создаёт на каждый вызов временный контекст команды `Mutable` с параметрами и вызывает `execute(std::shared_ptr<CommandContext>)`. Параметры команда получает только из своего контекста. Временный контекст не регистрируется в глобальном дереве.
- Синтаксис вызова: `command param=value, param2="текст с пробелами"`. Обычный текст получает mime `text/plane`; доступны строки, числа, `true`/`false`, блоки `<<json>>…<</json>>`, `<<xml>>…<</xml>>`, `<<ini>>…<</ini>>`, `<<text>>…<</text>>`. Эквивалент из кода — `executeCommand(name, QMap<QString, QString>)`.
- Синтаксис DSL и устройство парсеров (`SourceCursor`, `IParser`, `IAst`, `ParserCommand`, `parser/README.md`) подробно описаны в [архитектуре](docs/development/architecture.md#парсер-dsl); не меняйте грамматику локально в команде.
- Системные параметры — значения глобального контекста с описаниями в `SystemOptionsRegistry`; документ `SystemOptionsDocument` работает через роль `DocumentRule::SystemOptions` (`.options`, `Mutable`) и `SystemOptionsStore` (`<профиль>/options.yaml`). `.documents` создаётся `ReadOnly`, чтобы документы не меняли настройки.

### Документы, оболочка и расширения

- Документ хранит состояние в переменных своего контекста и доступен через `MainWindow::document(id)`/`documentContext(id)`. Новый документ получает `{creator}.documents.{id}`; источник задаёт `MainWindow::createWidget`. Контекст документа доступен только через контракт `DocumentWidget`/`CommandContext`, а не через обход `MainWindow`. Стандартные переменные — `location` (адрес, подсказка вкладки), `title`, `glyph`, `modified`, `color`, `xtype`, `class.name`; конкретные документы добавляют свои (`path`, `store`, `headers`, …). Метаданные типа (`IDocumentMetadata`) задают обязательные переменные; `documentVariables()`/`applyDocumentVariable()` обеспечивают синхронизацию контекста с UI.
- Активный документ центральной области публикуется в глобальной переменной `documents.active.context`; панели справа и снизу её не подменяют. Документы и панели связываются сигналами контекста (`variableChanged`, `eventFired`, `documentAttached`, `documentActivated` и др.) и пакетными изменениями (`beginVariablesBatch`/`endVariablesBatch` → событие `variables.batch.complete`).
- Документ-синглтон один на приложение, его id равен `xtype`; `WidgetRegistry::documentId(type, id)` возвращает `xtype` для синглтона, а повторное создание активирует уже открытый документ. Обычный документ можно создавать в любом количестве и любой зоне.
- Новая документная UI-оболочка строится только через `MainWindow` и `WidgetRegistry` (мобильный chat-only UI — отдельно, см. выше); старые MDI-окна и `main_frame` не развивайте. Точки расширения UI: `ICommand`, сервисы через `ServicesRegistry`/`IServicesFactory`, типы виджетов и панелей через `WidgetRegistry`, модули и CMake-цели, темы, языки/правила подсветки, formatter-плагины.
- **Критический инвариант:** контент документа не растягивает и не перемещает окно. Изменение виджета/панели не должно ломать это; тест — `TestUiZones::documentContentDoesNotStretchWindow`.
- `WidgetsBuilder` заполняет `WidgetRegistry`; `WidgetTypeHandler` задаёт `className`, `xtype`, признак `singletone`, при необходимости `title` и `DocumentRule`; `MainWindow::createWidget` создаёт документ, беря роль из реестра. Не регистрируйте фабрику в обход `WidgetRegistry`.

### Сервисы, ресурсы, базы и деревья

- Сервисы не создаются напрямую. Единственная точка сборки — `ServicesFactory` в `src/Executable/RedComplexLauncher/services.cpp`, наследник `ServicesRegistry` и `IServicesFactory`. Регистрация — `registerFactory<T>(lambda)`, зависимости — `LazyPtr<T>`, получение — `get<T>()`; сервис — `commandController->services()->get<T>()`. Владелец сервисов — `ServicesRegistry` (`unique_ptr`), поэтому сервисам-`QObject` не назначайте родителя. `ServicesRegistry::get<T>()` создаёт сервис при первом обращении и возвращает `nullptr`, если тип не зарегистрирован.
- Разделяйте хранение и предметную логику: `*DataProviderDb` отвечает за хранение и ленивую загрузку узлов, `*Service` принимает `ILazyNodesDataProvider*` и операции предметной области; сервис не наследует поставщика.
- `Resources` — глобальное состояние путей, переменных и `DataStreamContainer`; профиль настроек — `<path.profile>/profiles/<имя>` (`appearance.yaml` и `options.yaml`). `default` закреплён за неавторизованным пользователем; `Resources::allowsEncryptedStores()` для него ложно, поэтому зашифрованные базы недоступны до входа. Подробности профилей — [docs/profiles](docs/profiles/README.md).
- Схемы и изменения БД — только миграциями в `src/Configurations/database_types/migrations/<тип>/`; тип описан в `src/Configurations/database_types/<тип>.yaml` и включён в `src/Configurations/bootstrap.yaml` (`database-types.items`). Новый тип/миграция добавляются по правилам [типов БД](docs/database-types/README.md). Доступ к базе — через `DatabasesService::connection(...)`/`verifyDatabaseFile`, а не ручным открытием соединения.
- `BootstrapContextBuilder::reload()` идемпотентен: повторный вызов переиспользует контексты `.database.types.*`, обновляет значения и отпускает типы, удалённые из конфигурации. Не создавайте дубликаты и не ломайте повторный reload.
- `DatabasesService::reloadAliases()` (синоним `reloadDatabases()`) закрывает открытые соединения и перечитывает типы и реестр баз.
- Ленивое дерево: контракт `ITreeNode::children()` — `std::nullopt` означает лист, пустой список — детей надо загрузить при раскрытии, непустой — дети переданы. «Узел всегда открыт» хранится в поле `expanded` таблицы узлов; `LazyNodesDataProviderDb` рекурсивным CTE сразу отдаёт вложенные узлы раскрытых веток. `add()` пишет признак, `update()` его не трогает; поиск поле не использует. Пошаговое дерево `DrillDownTree` использует общие классы `tree_view/` и не дублирует их.
- Свойства узла — `QVariantMap` с mime-типами; в SQLite они хранятся в `<table>_properties` и `<table>_properties_mime_types`, значения — текстом. Не смешивайте параметры узла с переменными контекста.

### Переходные состояния — не развивать как актуальные

- `src/Legacy/Launcher/main_frame.*` (`LauncherMainFrame`) — старая оболочка на `MdiArea`; текущий `main.cpp` её не инстанцирует. Новые UI-решения — только в `Libs/DocumentsUI/ui/main_window`.
- `src/Legacy/**` не входит в сборку и служит источником старых решений; не добавляйте его в цепочку компиляции без отдельного решения.
- `Libs/DataFormat` — legacy-слой форматов Fallout 2; новый код на него не опирается. `Libs/DataStream` — рабочий слой бинарного чтения и виртуального текстового буфера (`paged_text`), используемый редактором и модулями.
- Старые `Instruction` и `ScriptProgram` удалены: их заменили `CommandContext` и `ParserCommand`. Не восстанавливайте их как параллельный механизм команд.
- Временные ограничения из [архитектуры](docs/development/architecture.md#переходные-состояния-и-ограничения) снимаются только вместе с обновлением документа и тестов; не превращайте их в постоянный контракт без явного решения.

## 4. Карта: задача → где читать

| Задача | Владелец |
|---|---|
| Стиль, именование, форматирование, include, pimpl, логирование, Qt Test | [Соглашения о коде](docs/development/style.md) |
| Слои и зависимости, запуск, контексты, парсер, БД, lazy tree, оболочка, расширения, ограничения | [Архитектура](docs/development/architecture.md) |
| Существующие классы, библиотеки, цели сборки, тесты | [Каталог компонентов](docs/development/components.md) |
| Как устроена документация и куда добавлять правило; upkeep корня | [Разработка](docs/development/README.md) |
| Контексты: режимы, переменные, буферы, события, владение и очистка | [Контексты](docs/contexts/README.md) |
| Документы, зоны, `DocumentWidget`, контексты документов, метаданные | [Документы](docs/documents/README.md) |
| Команды, синтаксис, параметры, `ICommand`, вывод и встроенные команды | [Консоль](docs/console/README.md), [команды](docs/console/commands.md) |
| Запуск, CLI-параметры, темы и приложение при старте, сброс конфигурации | [Запуск](docs/launch/README.md) |
| `Application`, `MainWindow`, `WidgetRegistry`, декларативный UI (`main.yaml`) | [Архитектура](docs/development/architecture.md), [документы](docs/documents/README.md) |
| Большие файлы, страницы, undo/redo, поиск, режим чтения, буферы контекста | [Виртуальный редактор](docs/editor/README.md) |
| Подсветка, языки, правила, `LanguageService`, text chunks | [Подсветка](docs/highlighting/README.md) |
| Проводник: адреса, источники, панели, поиск, операции, корзина | [Проводник](docs/directory-explorer/README.md) |
| FetchApi: запросы, заголовки, контекст, документ, ошибки | [FetchApi](docs/fetch-api/README.md) |
| SystemRouter: устройство, узлы, скрипты, консольные команды | [SystemRouter](docs/system-router/README.md), [узлы](docs/system-router/nodes.md), [скрипты](docs/system-router/scripts.md) |
| Профили и рабочая копия конфигурации | [Профили](docs/profiles/README.md) |
| Типы БД, миграции, пути и реестр баз | [Типы БД](docs/database-types/README.md) |
| Резервное копирование и восстановление БД | [Резервное копирование](docs/database-backup/README.md) |
| Документ `database-query` и просмотр SQL | [Просмотр БД](docs/database-query/README.md) |
| Внешний вид и стили темы | [Внешний вид](docs/appearance/README.md) |
| Interaction, инструменты и виды | [Interaction](docs/interaction/README.md) |
| Доска: карточки, связи, панорама, undo/redo | [Board](docs/board/README.md) |
| Лента из карточек, блоки markdown, история и глубина | [Лента](docs/feed/README.md) |
| Сеть, совместная работа, серверы | [Сеть](docs/networking/README.md), [серверы](docs/collab-servers/README.md) |
| TCP/TLS комнаты, мобильный chat-only клиент, outbox/sync | [Мобильный чат](docs/mobile-chat/README.md), [серверы](docs/collab-servers/README.md), [сеть](docs/networking/README.md) |
| Идентичность и шифрование | [Идентичность](docs/identity/README.md) |
| Метрики и диагностика | [Метрики](docs/metrics/README.md) |
| Релизы | [Релизы](docs/releases/README.md) |

Полный индекс — [docs/README.md](docs/README.md). Новый тематический документ добавьте в индекс и свяжите с ним карту или `docs/development/README.md`.

## 5. Рабочий процесс и upkeep документации

1. Ветка функции: `git checkout -b feature/your-feature`.
2. Внесите минимальное изменение по стандартам выше; для нового поведения сначала определите его владельца-документ.
3. Соберите и прогоните релевантные тесты; для UI-изменений проверьте инвариант размера окна. Не запускайте сборку/тесты ради одного изменения документации.
4. Коммит с понятным сообщением: `git commit -m "Description of changes"`; затем push/PR по настройкам репозитория, когда изменение готово.
5. Обновите документацию вместе с кодом. Новую подробность кладите владельцу (тематический README, `style.md`, `architecture.md` или `components.md`), а не в корень. В корне остаются только нормативное правило и маршрут.
6. Перед завершением изменения документации проверьте ссылки, отсутствие дублей и размер: `powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\check-agents-size.ps1`. Лимит корня — 32 768 байт UTF-8; цель — 20–32 КБ. Подробности — в [инструкции по разработке](docs/development/README.md).
