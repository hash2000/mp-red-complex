# Контекст проекта RedComplex для SourceCraft Code Assistant

RedComplex — это multiapp на C++20 с Qt6, модульной архитектурой и акцентом на extensibility. Текущая версия — modular multiapp, not a game, with pluggable modules, data libraries, and a shared engine layer.

## Языковые стандарты

- Эталонная локаль - русская (ru)
- Все комментарии и документация предпочтительно на русском языке

## Команды сборки

### Требования

- CMake 4.1+
- Компилятор с поддержкой C++20 (MSVC или GCC)
- vcpkg для управления зависимостями

### Сборка проекта

```bash
# Конфигурация с CMake (используя toolchain vcpkg)
cmake -B build -S . -DCMAKE_TOOLCHAIN_FILE=[vcpkg-root]/scripts/buildsystems/vcpkg.cmake

# Штатная конфигурация x64-Clang-Debug собирается clang-cl: VS-профиль
# (CMakeSettings.json, локальный и не коммитится) и build/reconfigure-build.ps1
# задают компилятор для C и C++, поэтому кэш CMake нельзя переиспользовать
# после смены компилятора — каталог сборки конфигурируется заново.
cmake -B build/x64-Clang-Debug -S . -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_C_COMPILER="<VS>/VC/Tools/Llvm/x64/bin/clang-cl.exe" \
  -DCMAKE_CXX_COMPILER="<VS>/VC/Tools/Llvm/x64/bin/clang-cl.exe" \
  -DVCPKG_TARGET_TRIPLET=x64-windows \
  -DCMAKE_TOOLCHAIN_FILE=[vcpkg-root]/scripts/buildsystems/vcpkg.cmake

# Сборка всех целей
cmake --build build --parallel

# Сборка конкретной цели
cmake --build build --target Launcher
```

### Запуск приложений

```bash
# Запуск Launcher
./build/{Configuration}/Launcher

# Пример:
# Configuration = x64-Clang-Debug
# Запуск:
# ./build/x64-Clang-Debug/Launcher
```

### QT_PLUGIN_PATH (обязательно для Qt-тестов и приложения)

На Windows Qt не находит platform plugin, если не задан `QT_PLUGIN_PATH`:
`Could not find the Qt platform plugin "windows"`. Не запускайте `ctest` или
тестовые `.exe` напрямую без этой переменной.

Штатный способ — скрипты `scripts\run-tests.ps1` и `scripts\run-test.ps1`: они
сами вызывают `Initialize-RedComplexTestEnvironment`, проверяют существование
platform plugins и выставляют `QT_PLUGIN_PATH` для текущего каталога сборки
(неверный унаследованный путь заменяется). Для `build\x64-Clang-Debug` путь
такой:

```text
build\x64-Clang-Debug\vcpkg_installed\x64-windows\debug\Qt6\plugins
```

Если запускаете `ctest` вручную, сначала выполните в той же сессии PowerShell:

```powershell
$env:QT_PLUGIN_PATH = (Resolve-Path 'build\x64-Clang-Debug\vcpkg_installed\x64-windows\debug\Qt6\plugins').Path
ctest --test-dir build\x64-Clang-Debug --output-on-failure
```

Для Release-сборки используется
`build\x64-Clang-Release\vcpkg_installed\x64-windows\Qt6\plugins`.

### Запуск тестов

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

`-ExecutionPolicy Bypass` нужен, если PowerShell блокирует локальные `.ps1`.
Наборы тестов описаны в `scripts\_common.ps1` (`Get-RedComplexTestSuites`),
актуальный список — `scripts\list-tests.ps1`.

---

## Стандарты кода

### Общее

- **Язык**: C++20
- **Фреймворк Qt**: Qt6 (Core, Gui, Widgets, OpenGLWidgets)
- **Зависимости**: EnTT (entity-component system), ZLIB

### Организация файлов

- Заголовочные файлы: расширение `.h`
- Файлы реализации: расширение `.cpp`
- Использовать `#pragma once` для защиты заголовков (не `#ifndef`)
- Порядок включения: заголовки проекта, затем заголовки Qt, затем стандартная библиотека
- Стараться прописывать реализацию максимально в .cpp, .h должны содержать только объявления, где это возможно, кроме случаев, когда объявление и реализация приватные на уровне .cpp (пример: class MyClass::Private, всегда пишется в .cpp)
- Класс, который существует только для обслуживания другого класса, хранится в подкаталоге, названном по обслуживаемому классу: например `NewDocumentDialog` создан для `MainWindow` → `src/Libs/DocumentsUI/ui/main_window/new_document_dialog.h/cpp`. Когда класс перестаёт принадлежать одному конкретному классу и становится общим (например, в процессе рефакторинга), его переносят в общий каталог своего слоя.

### Виджеты и документы модулей

- Самостоятельный виджет модуля хранится в `src/Content/{Module}/widgets/{widget_name.h/cpp}`; он не знает о документе и его состоянии.
- Виджет, который открывается как документ и сохраняет состояние, оборачивается в `DocumentWidget`: обёртка-документ хранится в `src/Content/{Module}/documents/{document_name.h/cpp}` и ведёт путь, признак изменения, сохранение и реакции на изменение состояния.
- Любой виджет, созданный `MainWindow::createWidget` в любой зоне, считается документом: если фабрика вернула не `DocumentWidget`, его оборачивает `DocumentWidgetStub`. Виджет без собственного класса-документа всё равно получает контекст `.documents.{id}` и участвует в общем дереве документов.
- **Новый класс документа регистрируется в теме.** Вместе с `WidgetsBuilder` обязательно добавляются цвет и глиф вкладки в `src/Configurations/assets/themes/{тема}/documents.yaml` — по полному имени класса **и** по xtype, в обеих секциях `tabs.colors` и `tabs.glyphs`. Без записи вкладка получает цвет темы и стандартный глиф `📄`, и документ теряется среди остальных. Это относится и к панелям оболочки, если у них есть вкладка.

### Соглашения об именовании

- **Классы**: `PascalCase` (например, `ApplicationController`)
- **Интерфейсы**: `PascalCase` с префиксом `I` (например, `IInventoryRepository`)
- **Реализации**: `PascalCase` с суффиксом `Impl` (например, `InventoryRepositoryJsonImpl`)
- **Функции/Методы**: `camelCase` (например, `executeCommand`)
- **Константы**: `kPascalCase`
- **Файлы**: соответствуют имени класса (например, `app_controller.h` / `app_controller.cpp`)
- **Переменные класса**:
  - в `Private`-классе, спрятанном по pimpl, — без специального префикса, `camelCase` (например, `commandController`, `loginWidget`);
  - в классе без pimpl — с префиксом `_`, далее `camelCase` (например, `_documentPath`, `_items`).

```cpp
class CommandProcessor::Private {
public:
	Resources* resources;                              // pimpl: без префикса, camelCase
	std::map<QString, std::unique_ptr<ICommand>> commands;
};

class DocumentWidget : public QWidget {
private:
	QString _documentPath;                             // без pimpl: префикс `_`
	QList<Document*> _documents;
};
```

### Форматирование

- **Отступы**: 2 пробела (табы преобразуются в пробелы)
- **Окончания строк**: CRLF (Windows)
- **Фигурные скобки**: открывающая скобка на той же строке для функций/классов
- **Лишние пробелы в конце строк**: удаляются
- **Финальный перевод строки**: обязателен
- **Операторы инкремента/декремента**: использовать постфиксную форму (`x++`, `x--`) вместо префиксной (`++x`, `--x`)

```cpp
for (int z = 0; z < 16; z++) // Да
for (int z = 0; z < 16; ++z) // Нет
```

### Импорты и предварительные объявления

- Использовать предварительные объявления, чтобы избежать лишних включений в заголовках
- Группировать включения по категориям:
  1. Соответствующий заголовок (в .cpp файлах)
  2. Заголовки проекта (в кавычках)
  3. Заголовки Qt (в угловых скобках)
  4. Стандартная библиотека (в угловых скобках)

```cpp
#pragma once
#include <QObject>
#include <memory>

class MyClass;  // Предварительное объявление

class MyClass : public QObject {
Q_OBJECT
public:
    MyClass(QObject* parent = nullptr);
		~MyClass() override;
};
```

### Управление памятью

- Использовать `std::unique_ptr` для эксклюзивного владения
- Использовать `std::shared_ptr` для разделяемого владения
- Использовать `std::make_unique<T>()` и `std::make_shared<T>()` для создания
- Предпочитать идиому pimpl (`std::unique_ptr<Private>`) для сокрытия деталей реализации

```cpp
class MyClass::Private {
public:
    Private(MyClass* parent) : q(parent) {}
    MyClass* q;
    std::unique_ptr<Helper> helper;
};

MyClass::MyClass()
: QObject(parent)
, d(std::make_unique<Private>(this)) {
}

MyClass::~MyClass() = default; // or implementation
```

### Типы и современный C++

- Использовать `std::optional<T>` вместо нулевых указателей для nullable возвращаемых значений
- Использовать `std::span` для представления массивов
- Использовать range-based for циклы с `const auto&`
- Использовать structured bindings где уместно

```cpp
auto result = getStream(container, path);
if (result.has_value()) {
    // использовать *result или result.value()
}

for (const auto& entry : entries) { }
```

### Обработка ошибок

- Использовать исключения экономно с типами, производными от `std::exception`
- Логировать ошибки с помощью `qWarning()` или `qInfo()`
- Использовать `Q_UNUSED()` для намеренно неиспользуемых параметров

```cpp
try {
    auto item = std::make_unique<DatFile>();
    item->loadFromFile(path);
}
catch (std::exception& ex) {
    qWarning() << "Failed to load:" << ex.what();
    return;
}
```

### Qt-специфичные паттерны

- Использовать макрос `Q_OBJECT` во всех классах, производных от QObject
- Использовать сигналы/слоты для паттерна наблюдателя Qt
- Использовать `QPointer<T>` для указателей на QObject, которые могут стать невалидными
- Переопределять виртуальные методы с указателем `override`
- Использовать `QDir`, `QFileInfo` для файловых операций

### Логирование

- `qDebug()` - отладочная информация
- `qInfo()` - общая информация
- `qWarning()` - предупреждения (некритические ошибки)
- `qCritical()` - критические ошибки
- `qFatal()` - фатальные ошибки (прерывание)

### Структура проекта

- src/Content/{ModuleName} - модули системы, сейчас подключаются статически, в дальнейшем будет реализовываться система динамической подгрузки
- src/Libs/Base - базовые, независимые классы и методы
- src/Libs/BaseWidgets - базовые виджеты системы, в том числе текстовый редактор (`editor/`: `PagedTextEditor`, подсветка и форматтеры)
- src/Libs/DataFormat - legacy блок, сейчас тут модели и методы десериализации .dat файлов от игры fallout 2, в дальнейшем будут вынесены в отдельный модуль
- src/Libs/DataStream - библиотека с базовыми методами для работы с бинарными данными, а также виртуальным текстовым буфером (`paged_text`: модель страниц, история, индексатор, чанки, поиск, `TextLayout`, `PagedTextCursor`); переиспользуется виджетами, модулями и командами. Бинарная часть исторически связана с DataFormat.
- src/Libs/Engine - ядро системы без пользовательского интерфейса: контексты, команды, парсер DSL, сервисы, профили и конфигурация; пригодно для консольного приложения
- src/Libs/DocumentsUI - пользовательский интерфейс документов: `Application`, `MainWindow`, `DocumentWidget`, панели, темы, `DocumentsUiController` и `WidgetRegistry`
- src/Libs/Graphics - подразумевается, как библиотека с виджетами и классами для работы с графикой
- src/Libs/Resources - библиотека по управлению и хранению глобальных ресурсов системы - переменные, директории, встроенная база данных
- src/Configurations - базовая конфигурация системы, будет устанавливаться вместе с готовым приложением как эталонная. тут скрипты, и yaml файлы с описанием частей системы. подразумевается , что будет модифицироваться пользовательская копия конфигурации
- src/Legacy - старые исходники, в них есть решения , которые будут возвращены в основной проект, после того как будет обновлена система загрузки приложения. не включена в цепочку компиляции.
- src/externals - внешние зависимости, которых нет в vcpkg. при работе с зависимостями - vcpkg предпочтительнее, всегда стараться брать из него.

### Распространённые паттерны

#### Соединения сигналов/слотов

```cpp
connect(d->controller, &Controller::valueChanged,
        this, &MyClass::onValueChanged);

// Для пользовательских сигналов
signals:
    void mySignal(const QString& value);
```

#### Система свойств

```cpp
Q_PROPERTY(int count READ count WRITE setCount NOTIFY countChanged)
```

#### Модульное тестирование (Qt Test Framework)

Тесты расположены в директории `tests/` и используют Qt Test Framework.

**Структура тестового файла:**

```cpp
#include <QtTest/QtTest>
#include "ApplicationLayer/items/items_service.h"

class TestMyClass : public QObject {
    Q_OBJECT

private slots:
    void init();              // Перед каждым тестом
    void cleanup();           // После каждого теста
    void testMyFunction();    // Тестовая функция
};

void TestMyClass::testMyFunction() {
    // Arrange
    ItemsService service(dataProvider);

    // Act
    const auto item = service.duplicate("item-id");

    // Assert
    QVERIFY(item != nullptr);
    QCOMPARE(item->entityId, QString("item-id"));
}

QTEST_MAIN(TestMyClass)
#include "test_all.moc"
```

**Ключевые макросы тестов:**

- `QVERIFY(condition)` — Проверить, что условие истинно
- `QCOMPARE(actual, expected)` — Сравнить значения
- `QTEST_MAIN(TestClass)` — Точка входа для тестов

### Архитектура и дизайн

#### Слои и зависимости

RedComplex — multiapp: общая оболочка и движок отделены от прикладных модулей, зависимости направлены только вниз.

```
Launcher              точка входа и композиция: main.cpp, ApplicationController, ServicesFactory, окна MDI
 └─ Content/{Module}  модули: команды, сервисы, провайдеры данных, модели, виджеты, миграции
     └─ Libs/DocumentsUI  GUI-слой: Application, MainWindow, DocumentWidget, панели, темы, WidgetRegistry
         └─ Libs/Engine   контексты, команды, парсер DSL, сервисы, профили и конфигурация
             ├─ Libs/Resources   Variables/Directories, SQLite (SQLCipher), миграции, WAL
             ├─ Libs/Graphics    OpenGL-виджет, камера, шейдеры, текстуры, тайлы
             ├─ Libs/BaseWidgets MdiArea, lazy tree, панель свойств, ribbon, редактор (`editor/`)
             └─ Libs/Base        утилиты, исключения, crypto, container_view
```

- `src/Launcher` → цель `Launcher` (`qt_add_executable`): `LauncherApplication`, `ApplicationController`, `Controllers`, `Services` (фабрика сервисов), `WidgetsBuilder`, команды `documents`/`info-panels`/`side-panels` и конкретные MDI-окна (legacy).
- `src/Libs/DocumentsUI` → статическая `RedComplexDocumentsUI`: `Application`, `MainWindow`, `DocumentWidget`, панели, темы и `WidgetRegistry`; зависит от `RedComplexEngine` и `RedComplexBaseWidgets`.
- `src/Libs/Engine` → статическая `RedComplexEngine`: система команд и контекстов, парсер DSL, `ServicesRegistry`, профили и конфигурация. Не зависит от `DocumentsUI`, `BaseWidgets` и Qt Widgets, поэтому может использоваться в консольном приложении.
- `src/Content/*` → статические `RedComplex<Module>`: ConsoleModule, DatabaseModule, DirectoryExplorerModule, UsersModule, FetchApiModule, MessagerModule, SystemRouter, TextEditorModule.
- `src/Libs/*` → инфраструктура, не знающая о прикладных модулях (Base, BaseWidgets, Resources, Graphics, DataStream, DataFormat). `RedComplexBaseWidgets` содержит редактор (`editor/widgets`: `PagedTextEditor`, `SearchBar`, `EncodingDialog`, `EditorEncodings`; `editor/highlights`, `editor/formatters`, `editor/navigation`, `extensions`) и поэтому линкует `RedComplexBase`, `RedComplexDataStream` и `RedComplexResources`.
- `src/externals` — внешние зависимости, которых нет в vcpkg (сейчас `FastNoiseLite`, header-only).
- Состав сборки задают `src/Libs/CMakeLists.txt` и `src/Content/CMakeLists.txt`, линковка — `src/Launcher/CMakeLists.txt`; пакеты ищутся в `cmake/modules.cmake` (Qt6 Core/Gui/Widgets/OpenGL/OpenGLWidgets/Network/Xml/Svg/Concurrent/Core5Compat, ZLIB, EnTT, sqlcipher, OpenSSL, libsodium, yaml-cpp; `qt5compat` ставится из vcpkg ради `QTextCodec` для кодировок документа).
- Исходники собираются через `file(GLOB_RECURSE SRCS .../*.cpp)`; заголовки доступны через `include_directories(src)` из корневого `CMakeLists.txt`. Новый .cpp в существующем каталоге подхватывается автоматически, новый каталог-модуль нужно добавить в `add_subdirectory`.

#### Основной поток запуска

1. `main()` (`src/Launcher/main.cpp`) создаёт `LauncherApplication` — наследника `Application` — и вызывает `run(argc, argv)`.
2. `Application::run()` (`src/Libs/DocumentsUI/application.cpp`) оборачивает запуск в try/catch: любое `std::exception` приводит к `qFatal()`.
3. `Application::Private::tryRun()` выполняет инициализацию:
   - создаёт `Resources`, настраивает `QSurfaceFormat` (OpenGL 3.3 Core, depth 24, MSAA 4, double buffering), атрибуты Qt (HighDPI, `AA_ShareOpenGLContexts`, `QSettings::IniFormat`) и создаёт `QApplication`;
   - `setupResources()`: `Resources::load()` (создаёт и выбирает профиль `profiles/default`) → `registerTypes()` (`AssetsViewItemType`, `ProgramOpCode`) → `BootstrapManager::reload()` (значения `appearance` из `bootstrap.yaml`, настройки профиля, тема);
   - вызывает `buildCommandController(resources)` — точку расширения приложения; `LauncherApplication` создаёт здесь `ApplicationController` и вызывает `init()`;
   - создаёт `BootstrapContextBuilder(commandController)` и вызывает `reload(bootstrapConfig)` — появляются контексты `.database.types.<name>` с описанием типов баз из `bootstrap.yaml`;
   - создаёт `ClassManager(resources, commandController)` и вызывает `createViewport(config.appearance.application)` — оболочка строится по `applications/{name}/main.yaml`; если описание недоступно, берётся `MainWindow` со встроенными панелями (fallback);
   - показывает вьюпорт и уходит в `QApplication::exec()`. На Windows до первого кадра системный `WM_ERASEBKGND` заливается цветом `QPalette::Window` через `QAbstractNativeEventFilter` (`ThemedEraseFilter`), поэтому белая вспышка не появляется; через секунду фильтр снимается, дальше фон рисует Qt.
4. `ApplicationController::initContext()` (это `CommandController::initContext()`, вызывается из `init()`) создаёт `CommandProcessor`, `Controllers` (`WindowsController`, `ActionPanelController` — legacy) и `Services` (фабрику), регистрирует команды `help`, `echo`, `variables`, `variable`, `buffers`, `documents`, `info-panels`, `side-panels`, `users`, `directory-explorer`, `fetch-api`, `buffer`, `buffer-cursor`, `buffer-edit`, `buffer-read`, а `WidgetsBuilder` заполняет `WidgetRegistry` нативными классами виджетов.
5. `BootstrapManager::reload()` (Engine) читает `bootstrap.yaml` из `path.profile` как значения по умолчанию, применяет `Profile` (`profiles/<имя>/appearance.yaml`, пустой профиль создаётся из `appearance`), проверяет каталог темы, публикует `path.theme` и отдаёт конфигурацию через `config()`; `Application` (DocumentsUI) применяет тему через `ThemeManager` + `PaletteParser`, а декларативный UI грузит уже `ClassManager`.
6. Виртуального `createMainFrame()` в текущем коде нет. `LauncherMainFrame` (`src/Launcher/main_frame.*`) — предыдущая оболочка на `MdiArea`, в текущем запуске не инстанцируется, но компилируется.

#### Команды и контексты

- `CommandController` (`Libs/Engine/scripting/command_controller.*`) — владелец `globalContext()`, `Resources`, `SystemOptionsRegistry` и `BackgroundTaskRegistry`; не знает о виджетах. `execute(text)` и `executeCommand(name, args)` создают локальный дочерний контекст и передают его в `CommandProcessor`. Вывод — только через `print*`, которые эмитят `outputRequested` через `QMetaObject::invokeMethod(..., Qt::QueuedConnection)`, поэтому печатать можно из любого потока. UI-надстройка — `DocumentsUiController` (`Libs/DocumentsUI/documents_ui_controller.*`): владеет `WidgetRegistry`, активным `MainWindow` и регистрирует UI-параметры.
- `CommandContext` (`scripting/command_context.*`) — узел дерева контекстов: глобальный имеет пустое имя и namespace `.`; `createScopedContext(name)` создаёт дочерний и регистрирует его в глобальном контексте по namespace (`.`-цепочка, например `.test1.test2`); `context(ns)` ищет по namespace; `nameSpaces()` перечисляет живые namespace (`nameSpaces(false)` — вместе с записями, чьи владельцы уничтожены, это диагностика и тесты очистки); `childContexts()` отдаёт только живых прямых детей. Мёртвых контекстов система не видит: их убирает очистка. Владение — `std::shared_ptr`, ссылки на детей — слабые (поэтому владелец контекста обязан держать `shared_ptr`, иначе узел исчезает).
- Переменные контекста: имя — произвольная строка, точки допустимы (`wal.checkInterval`). API: `setVariable`, `variable`, `hasVariable`, `variables`, `variableNames`; значения — `QVariant`. Значение хранится одной записью (`QVariant` + mime-типы), а имена — ключи этой записи: `setVariableAlias(alias, target)` добавляет записи второе имя, после чего оригинал и алиас равноправны. Оба имени видны в `variables()`/`variableNames()`/`ownVariables()`, запись по любому меняет одно значение, `variableChanged` приходит по каждому имени, `removeVariable` убирает только это имя. `setBufferAlias`/`removeBufferAlias` делают то же для буферов (`std::shared_ptr<ContextBuffer>`; алиас объявляется только для существующего буфера).
- `CommandContext::VariablesMode` задаёт отношение переменных к базовому контексту и может меняться в любой момент: `Lazy` — читает базовое значение, при записи делает свою копию; `Mutable` — читает и пишет общую переменную базового контекста; `ReadOnly` — запись запрещена (`setVariable` возвращает `false`); `Atomic` — при переключении получает копию видимых переменных и дальше живёт отдельно. Собственные переменные контекста изолированы в любом режиме.
- Буферы контекста: `ContextBuffer` (`scripting/command_context/context_buffer.*`) — именованное содержимое контекста, которое передаётся между контекстами по `std::shared_ptr` (не копируется). API контекста: `setBuffer`, `buffer`, `hasBuffer`, `removeBuffer`, `bufferNames`, `ownBufferNames`, `copyBuffer(from, to)` (полная независимая копия; собственный буфер-получатель обновляется на месте через `assignFrom`, поэтому ссылки и подключённые редакторы сохраняются), `setBufferMimeTypes`/`bufferMimeTypes`. Режим — тот же `VariablesMode` (`Atomic` копирует буферы при переключении); mime-типы хранятся в самом буфере, поэтому дочерний контекст может их изменить для всех владельцев. `bufferChanged(contextName, bufferName)` сообщает о создании/замене/удалении буфера и смене mime-типов; правка содержимого сигнала не даёт. `PagedDocumentBuffer` лежит в основе буфера: `loadFile`/`saveFile`, строки и страницы. Курсоры (`ContextBufferCursor`) и правки/чтение выполняются сразу по всем курсорам: `setCursors`/`addCursor`/`removeCursorAtLine`, `moveCursorsToLineStart`/`ToLineEnd`/`To`/`By`, `selectAll`, `insertText`/`deleteSelection`/`deleteAtCursors`/`replaceRange`, `selectionSize`/`selectionText`/`selectionLines`/`copySelectionTo`. `ContextBuffer` реализует `IPagedTextBuffer` (`Libs/DataStream/paged_text/i_paged_text_buffer.h`) и хранит права доступа «один писатель, много читателей»: `requestWriteAccess(owner)`/`releaseWriteAccess(owner)`/`hasWriteAccess(owner)`, `revision()`, наблюдатели `IPagedTextBufferObserver`; правки через API и `notifyChanged()` уведомляют читателей. `saveTo()` пишет файл и переиндексирует модель, сбрасывая изменённые страницы.
- Команды буферов TextEditorModule (`Content/TextEditorModule/commands/`): `buffer` (`create`, `remove`, `list`, `info`, `copy`, `share`, `load`, `save`, `clear`, `set-text`, `set-mime`), `buffer-cursor` (`set`, `add`, `remove`, `clear`, `list`, `line-start`, `line-end`, `to`, `by`, `select-all`), `buffer-edit` (`insert`, `replace`, `delete`, `backspace`, `replace-range`, `append`), `buffer-read` (`text`, `lines`, `size`, `into`). Рабочий контекст — параметр `context` (namespace), по умолчанию вызывающая сторона; `share` кладёт тот же `shared_ptr` в `target-context`, `copy` создаёт копию. Команды, меняющие содержимое (`set-text`, `clear`, `buffer-edit`, `buffer-read action=into`), получают доступ писателя через RAII-`BufferWriteGuard` и отказывают, пока буфер занят редактором; `buffer-cursor` и `read` доступны читателям.
- Команды контекста ConsoleModule (`Content/ConsoleModule/commands/`): `variables` (таблица видимых переменных контекста: имя, значение, mime, собственное/унаследованное), `variable` (`get`/`set`/`set-many`/`remove`; `mime` задаёт тип — integer/number/boolean/json; без `mime` сохраняются текущие типы; `set-many` перезаписывает несколько переменных значениями из контекста-источника `source`, по умолчанию вызывающей стороны, и отбрасывает служебные mime-пометки узла), `buffers` (таблица видимых буферов: строки, mime, курсоры, доступ писателя, происхождение). Рабочий контекст — `context` (namespace), по умолчанию вызывающая сторона.
- `BootstrapContextBuilder` (`scripting/bootstrap/bootstrap_context_builder.*`) — создаёт по `bootstrap.yaml` контексты `.database.types.<name>` с переменными `description`, `encrypted`, `wal.checkInterval`, `wal.maxSizeMb` и списком `migrations`; режим типов — `ReadOnly`, `reload()` идемпотентен и обновляет значения. Доступ к зашифрованным типам ограничивает профиль (см. «Ресурсы, профиль и базы данных»).
- `CommandProcessor` (`scripting/command_processor.*`) — реестр `std::map<QString, std::unique_ptr<ICommand>>` (имена в нижнем регистре). Строка команды разбирается `ParserCommand`; затем в значения параметров подставляются переменные контекста вызывающей стороны (блок `{{имя}}`, допустим и стиль биндинга DSL `{{.имя}}`; подставляется текст значения, структуры — компактным JSON; отсутствующая переменная — ошибка `В контексте нет переменной: …` в консоли, команда не выполняется), создаётся контекст команды (см. ниже), проверяются `minArgs`/`maxArgs`, вызывается `ICommand::execute(context)`, замеряется время и эмитятся сигналы `commandExecuted`/`commandError`. Подстановка работает для всех команд приложения, включая консоль, и для `execute()`, и для `executeCommand()`.
- `CommandContext` команды: scoped-контекст контекста вызывающей стороны (`parent->createScopedContext(name, false)`), имя — имя команды, режим — `Mutable`. Параметры разбора записываются в него собственными переменными (до переключения в `Mutable`, поэтому базовые переменные не перезаписываются), mime-тип значения доступен через `variableMimeType()`, набор из нескольких типов — через `variableMimeTypes()` (в строковом виде типы разделяются запятыми). Контекст живёт только на время вызова и не регистрируется в глобальном дереве (поэтому команда с именем scope, например `documents`, не подменяет сам scope).
- `ICommand` (`scripting/i_command.h`) — `name()`, `description()`, `help()`, `minArgs()`, `maxArgs()`, `execute(std::shared_ptr<CommandContext> context)`. Параметры команда читает из переменных своего контекста, имя команды — `context->name()`; доступ к приложению — через тот же контекст.
- Синтаксис строки: `command param=value, param2="текст с пробелами"`; параметры разделяются запятой, `\` экранирует символ внутри строки в кавычках. Значения читаются парсерами DSL (`ParserValue`): строка в кавычках, число, `true`/`false`, блоки `<<json>>…<</json>>`, `<<xml>>…<</xml>>`, `<<ini>>…<</ini>>`, `<<text>>…<</text>>`; обычный текст (`action=create`, `target=fetch-api`) — строка с mime-типом `text/plane`. Эквивалент из кода — `executeCommand(name, QMap<QString, QString>)` (значения получают mime-тип `text/plane`).

#### Документы и их контексты

Документы и панели, зависящие друг от друга, связываются только через `CommandContext`: у каждого документа свой контекст, а изменения видны соседям по сигналам.

- Любой виджет, созданный `MainWindow::createWidget` (в любой зоне — `Document`, `SidePanel`, `BottomPanel`), является документом: если фабрика вернула не `DocumentWidget`, он оборачивается в `DocumentWidgetStub`. Документ хранит свой контекст (`DocumentWidget::context`/`setContext`), доступен через `MainWindow::document(id)` и `MainWindow::documentContext(id)`.
- При `CommandController::init()` создаётся корневой контекст `.documents`. Новый документ получает контекст `{creator}.documents.{documentId}`: у документа, созданного из консоли или при загрузке описания приложения, это `.documents.{id}`; у документа, созданного другим документом (например, file explorer открывает редактор), — `.documents.{creator}.documents.{id}`.
- Источник документа — `creatorContext` в `MainWindow::createWidget`. `WidgetZoneCommand` выбирает его так: ближайший документ-контекст команды (`CommandContext::owningDocumentContext()`), иначе глобальный контекст, поэтому выбор контекста в консоли не влияет на место нового документа. `ClassManager` передаёт глобальный контекст. `createWidget(..., variables)` записывает начальные переменные в контекст документа до `setContext()`, поэтому документ читает их при инициализации.
- Состояние документа хранится в переменных его контекста: `DocumentWidget` синхронизирует `location` (адрес или путь, в котором работает документ; он же подсказка вкладки), `title` (краткое наименование, чаще всего из `location`; заголовок вкладки), `glyph` (явный значок; пустой — берётся из темы, затем `DocumentWidget::defaultGlyph()`), `modified`, `color` (явный цвет вкладки; невалидный — из темы), `xtype` (тип документа) и `class.name` (полное имя класса — по нему тема задаёт оформление вкладки), а конкретные документы — свои переменные (например, `PagedTextDocument` хранит `path`). Подсказка вкладки — значение стандартной переменной `location` (`DocumentWidget::tabToolTip()`/`tabToolTipChanged` отдают её панели вкладок): у текстового редактора это `path` (алиас `location`), у fetch-api — собранный адрес с query-параметрами (введённый адрес хранится в `title`), у explorer — текущий каталог активной панели, а на самом документе (рабочая область, лента) tooltip не выставляется. `DocumentWidget::variable(name, defaultValue)` читает значение и создаёт переменную с дефолтом, если её нет; `setVariable()` пишет в контекст. Наследники переопределяют `onContextAttached()` (чтение состояния при привязке контекста) и `onContextVariableChanged()` (реакция на внешние изменения). Для состояния из метаданных типа (`IDocumentMetadata::variables`) действует двунаправленная связь: `documentVariables()` отдаёт имена, `applyDocumentVariable()` применяет переменную к полям (контекст → UI) и вызывается базой при каждом изменении, `setDocumentVariable()` пишет поле в контекст (UI → контекст) с защитой от петли, `flushDocumentVariables()` фиксирует состояние интерфейса перед копированием (панель свойств вызывает его перед сборкой JSON). Реализуют fetch-api (`headers`, `body`, `params`, …), текстовый редактор (`path`) и резервное копирование БД (`store`).
- Роль документа (`DocumentRule`, `scripting/command_context/document_rule.h`) задаётся в `WidgetTypeHandler::rule` и описывает привилегии документа: `DocumentRule::Document` — текущее поведение (`.documents.{id}`, режим `Lazy`), `DocumentRule::SystemOptions` — документ системных настроек (контекст `.options`, режим `Mutable`). Роль реализуется interceptor'ом контекста (`IContextInterceptor`, `scripting/command_context/*`): он определяет scope и режим контекста, а также разрешение на запись/удаление переменных и отправку событий; проверки правил приоритетнее `VariablesMode`. `createContextInterceptor(rule)` — единственная точка расширения ролей, `CommandContext::setInterceptor()` позволяет назначить правила вручную. `MainWindow::createWidget` берёт роль из `WidgetRegistry::typeInfo(type)` и передаёт её в `createDocumentContext(id, rule)`.
- Системные настройки (`scripting/system_options/*`): сами значения — переменные **глобального контекста**, описания (подпись, тип, допустимые значения, значение по умолчанию) хранит `SystemOptionsRegistry` (`CommandController::systemOptions()`). `CommandController::initSystemContexts()` создаёт `.documents` как `ReadOnly` (документы не могут менять настройки), создаёт `.options` и записывает значения по умолчанию в глобальный контекст. Документ настроек — `SystemOptionsDocument` (`Libs/DocumentsUI/ui/main_window/`, xtype `system-options`), открывается кнопкой ⚙ на панели кнопок справа; встроенный параметр — `documents.tabs.order` (правило сортировки вкладок). Значения профиля хранит `SystemOptionsStore` (`scripting/system_options/system_options_store.*`) в отдельном `<профиль>/options.yaml`: `initSystemContexts()` накладывает его после значений по умолчанию, а `variableChanged` системного параметра сразу сохраняет файл.
- Документы бывают двух видов: **документ-синглтон** — один на приложение (панель свойств), живёт прямо в `.documents`, его id совпадает с `xtype`, а документы, которым он нужен, привязываются сами и ждут `documentAttached()`, если синглтон ещё не создан; **обычный документ** — создаётся в любом количестве в любой зоне. Признак `singletone` задаётся при регистрации типа в `WidgetRegistry`: для синглтона `WidgetRegistry::documentId()` всегда возвращает `xtype`, поэтому повторное создание (в том числе командой с другим `id`) активирует уже открытый документ.
- Сигналы `CommandContext`: `variableChanged(contextName, variableName, oldValue, newValue)` (только при реальном изменении значения), `eventFired(eventName)` (сработало событие контекста), `documentAttached(documentId)` (в контексте `.documents` появился документ), `documentActivated(documentId)` / `documentDeactivated()` (документ стал или перестал быть активным в любой зоне), `documentInvoked(documentId)` (другой документ вызвал существующий документ — повторный `createWidget` с тем же id).
- События и пакетное изменение переменных: `fireEvent(name)` отправляет `eventFired(name)` — на него подписываются документы (имя `variables.batch.complete` зарезервировано за пакетом). `beginVariablesBatch()` подавляет сигналы на отдельные переменные и копит их имена, `endVariablesBatch()` отправляет событие `variables.batch.complete` и очищает накопленное; `changedVariables()` отдаёт список изменённых переменных только внутри пакета (вне пакета — пусто), а `isVariablesBatchActive()` показывает состояние. Имя события доступно как `CommandContext::variablesBatchCompleteEvent()`.
- Активный документ отслеживает `MainWindow` (`activeDocumentId()`): переключение вкладки в `DocumentArea`, показ боковой или нижней панели. Активный документ **центральной области** публикуется в глобальной переменной `documents.active.context` (строка с полным именем контекста, `DocumentsActiveContext` в `scripting/documents_active_context.*`): её обновляет `MainWindow::Private::publishActiveDocumentContext()` по `DocumentArea::currentDocumentChanged`, а панели справа и снизу активный документ не подменяют. Переменная создаётся в `initSystemContexts()`; по ней панель свойств и команды находят контекст, состояние которого сохраняется в узле дерева.
- Владение: глобальный контекст и `.documents` принадлежат `CommandController`, реестр контекстов хранит слабые ссылки, а документ держит сильную ссылку на свой контекст; повторная регистрация после уничтожения прежнего контекста не считается конфликтом.
- Мёртвые контексты убирает `CommandContext::pruneDeadContexts()`: обход идёт от глобального контекста по всем вложенным, из реестров удаляются записи, чьи владельцы уже уничтожены (`std::weak_ptr::expired()`), возвращается число удалённых. `CommandController::init()` запускает фоновый поток `CommandContextCleanup` с `QTimer`: таймер живёт в фоновом потоке, а сама чистка выполняется в потоке контроллера через `Qt::QueuedConnection`, так как реестр принадлежит GUI-потоку. Период задаётся переменной `command.context.cleanupIntervalMs` (по умолчанию 30000 мс); поток останавливается в деструкторе контроллера.

#### Парсер DSL

- `SourceCursor` (`scripting/parser/source_cursor.*`) — курсор по исходнику: позиция, `SourceLocation`, пропуск пробелов и комментариев (`//`, `/* */`).
- `IParser` (`parser/i_parser.h`) — `parse(SourceCursor&, std::optional<ParseError>&)` возвращает `IAstPtr` либо `nullptr` (не подошло или ошибка), `tokens()` отдаёт статические токены.
- `IAst`/`AstBase` (`parser/i_ast.h`, `parser/base/ast_base.*`) — узел AST: параметры, типизированные дети (`setChild`/`children`) и локация.
- Реализации в `parser/base`: `ParserValue`, `ParserNumber`, `ParserVariable`, `ParserAttributesCollection`, `ParserAttribute`, `ParserInclude`, `ParserBindings`, `ParserIdentifiersSpace`, `ParserPass` — собираются композицией по принципу «первый подходящий парсер».
- `ParserCommand` (`parser/commands/parser_command.*`) — разбор строки вызова команды: имя команды (`name`), дети типа `parameter` с параметрами `name`, `value`, `mime-type`; параметры пишутся как `имя=значение` и разделяются запятой, значения читает `ParserValue` (блоки только в формате `<<json>>…<</json>>`), обычный текст — до пробела или запятой.
- Поддерживаемый синтаксис описан в `parser/README.md`: типы `var`/`string`/`bool`/`vec`/`number`, атрибуты в `[...]`, биндинги `{{.var}}`, директива `#include "..."`, namespace-пути через `.`.
- Тесты парсера: `tests/engine/test_command_parsers.cpp`, `test_command_parsers_palette.cpp`, `test_command_context.cpp`, `test_command_parser_command.cpp`.

#### Ресурсы, профиль и базы данных

- `Resources` (`Libs/Resources/resources.*`) — глобальное состояние: `Variables` (`VariablesContext`, `QVariantMap`), `Directories` (`DirectoriesContext`, ключ → `QDir`) и список загруженных `DataStreamContainer`.
- `Resources::load()` задаёт базовые пути: `path.bootstrap` (текущий каталог), `path.profile` (`QStandardPaths::AppConfigLocation` — рабочая копия конфигурации), `path.tools`, `path.databases`, `path.users`, `path.auth.words`, `path.profiles`; выбирает профиль `default` и публикует `path.profiles.current`; `BootstrapManager::reload()` добавляет `path.theme` (каталог активной темы). `loadProfile(userHash)` пересоздаёт пути профиля `path.users/{hash}` и выбирает профиль настроек `profiles/{hash}` (выход — снова `default`).
- Профиль настроек — каталог `<path.profile>/profiles/<имя>` (`Profile`, `Libs/Engine/profiles/profile.*`): `appearance.yaml` с `theme` и `application` (перекрывает значения по умолчанию из `bootstrap.yaml`) и отдельный `options.yaml` со значениями системных параметров. Пустой профиль при первом открытии инициализируется этими значениями. Имя `default` закреплено за неавторизованным пользователем (`Profiles::defaultName()`, `Libs/Resources/profiles/profile_name.*`), допустимы строчная латиница, цифры, `_` и `-`. Подробнее — `docs/profiles/README.md`.
- `Resources::allowsEncryptedStores()` ложно для профиля `default`: `DatabasesService::connection()`/`verifyDatabaseFile()` отказывают зашифрованной базе, `DatabaseBackupService` скрывает такие базы. После входа профиль с user hash доступ к ним разрешает.
- Эталонная копия конфигурации — `src/Configurations` (`bootstrap.yaml`, `applications/`, `assets/themes/`, `dataflow/`); приложение читает копию в профиле.
- Доступ к БД — через `DatabasesService::connection(имя)` (алиас) или `connection(тип, путь)`: описание типа (`encrypted`, `wal.*`, список `migrations`) читается из контекста `.database.types.<тип>`, а путь задаётся у базы (пустой — `data/<имя>.db`, относительный — от каталога `data` профиля). Реестр дополнительных баз хранится в `<path.profile>/databases.yaml`; база по умолчанию создаётся для каждого типа и называется так же, как тип. Ленивое открытие, `SQLiteConnection` (SQLCipher, ключ из `SecureBuffer`), `SQLiteWalManager`, `MigrationManager` (qint64-версии, up/down, откат, транзакционность).
- Список типов баз — только имена в `bootstrap.yaml` (`database-types.items`); описание каждого — отдельный `Configurations/database_types/<тип>.yaml` (`encrypted`, `wal.{checkInterval,maxSizeMb}`, `migrations`). Тип отключается удалением имени из списка: файл описания и SQL-миграции остаются на месте. Имя нормализуется к нижнему регистру, файл называется так же. Если профиль остался от предыдущей версии и в нём нет ни имени нового типа, ни `database_types/<тип>.yaml`, `BootstrapManager` добавляет тип с миграциями из эталонной конфигурации `path.configurations`; тип, описание которого в профиле есть, но убран из `items`, остаётся отключённым.
- Схемы БД задаются SQL-файлами из `Configurations/database_types/migrations/<тип>`; обычно у типа одна миграция, описывающая актуальную схему целиком, но данные можно добавлять отдельными миграциями (так сделано у `highlighting`: базовая схема и добавление популярных языков). Версии и файлы перечислены в описании `Configurations/database_types/<тип>.yaml` (`migrations[].{version,description,up,down}`), незаявленные файлы не загружаются; отсутствующие в профиле миграции типа `BootstrapManager` добирает из эталонной конфигурации.
- Резервное копирование — `DatabaseBackupService` (`Content/DatabaseModule/services/`): перечисляет базы из `DatabasesService`, копирует файлы баз в `<профиль>/backups/<alias>` (файл как есть, шифрование SQLCipher сохраняется), перед копированием делает `wal_checkpoint(TRUNCATE)`, перед восстановлением проверяет копию и сохраняет страховочную `*-before-restore.db`. Документ `DatabaseBackupDocument` (`documents/`, xtype `database-backup`, виджет `DatabaseBackupWidget`) хранит выбранную базу в переменной `store`. `DatabasesService` дополнительно отдаёт `databases`, `databasePath`, `createDatabase`, `copyDatabase`, `removeDatabase`, `closeDatabase`, `verifyDatabaseFile`.
- Низкоуровневые обёртки — `Libs/Resources/db/sqlite`: `SQLiteConnection`, `SQLiteReader`, `MigrationManager`/`Migration`, `SQLiteWalManager`.

#### Модули и сервисный реестр

- Типовая структура модуля `src/Content/{Module}`: `commands/` (команды консоли), `services/` (логика, `QObject`), `data_providers/` (интерфейсы `I*` и реализации `*Impl`/`*Db`), `models/`, `widgets/`, при необходимости `migrations/`.
- Сервисы не создаются напрямую: единственная точка сборки — `ServicesFactory` в `src/Launcher/services.cpp` (наследует `ServicesRegistry` и `IServicesFactory`). Регистрация — `registerFactory<T>(lambda)`, зависимости — `LazyPtr<T>` (`std::call_once`) и `get<T>()`. Доступ из команд и окон — `commandController->services()->get<T>()`. Владелец сервиса — `ServicesRegistry` (`unique_ptr`), поэтому сервисам-`QObject` не назначайте родителя: иначе родитель и реестр удалят объект дважды.
- `ServicesRegistry` (`Libs/Engine/services/services_registry.h`) — реестр «тип → экземпляр»: `get<T>()` создаёт сервис по фабрике при первом обращении и возвращает `nullptr`, если тип не зарегистрирован.
- `IServicesFactory`/`LazyPtr` (`services/i_services_factory.h`) — ленивая инициализация зависимостей без ручного порядка объявления.
- Зарегистрированы, в частности: `DatabasesService`, `DatabaseBackupService`, `DirectoryExplorerService`, `UsersService`, `UsersRegistryService`, `FetchApiService`, `FetchApiHeadersService`, `SystemRouterService`, `IDocumentStateClipboard` (реализация `SystemRouterDocumentStateClipboard`), `LanguageService`, `FormatterPluginManager`; провайдеры `UsersRegistryDataProviderDb`; `SystemRouterDataProviderDb` создаёт сам `SystemRouterService` для выбранной базы.
- Поставщик данных и сервис разделены: `*DataProviderDb` отвечает за хранение и ленивую загрузку узлов, сервис (`*Service`) принимает `ILazyNodesDataProvider*` и выполняет операции предметной области. Сервис не наследует поставщика.

#### Дерево с ленивой загрузкой (`Libs/BaseWidgets/tree_view/lazy_load`)

Общие классы узлов вынесены на уровень выше, в `tree_view/` (`i_tree_node.h`, `tree_data_node.*`, `tree_node_role.*`, `tree_node_state.*`, `tree_node_glyph.h`): их используют и ленивое дерево, и пошаговое `DrillDownTree`.

- Контракт `ITreeNode::children()`: `std::nullopt` — лист; пустой список — дети есть, но загружаются при раскрытии; непустой список — дети переданы, при раскрытии запрос не выполняется. `expanded()` задаёт начальное состояние узла.
- «Узел всегда открыт» — признак узла, который хранится в поле `expanded` таблицы (у `nodes` в `system_router` и у `queries` в `fetch_api`). Схему узлового хранилища задаёт миграция `20261128090000` (`Initialize database`): истории миграций нет, выпусков программы ещё не было. Данные (сиды) добавляются отдельными миграциями: у `highlighting` — популярные языки, у `fetch_api` — известные HTTP-заголовки (таблица `headers`, миграция `20261202190000`). `LazyNodesDataProviderDb::get()` читает поле и рекурсивным CTE (`join loaded as p on c.parent_id = p.id and p.expanded = 1`) сразу догружает вложенные узлы раскрытых веток: раскрытая ветка приходит целиком и дерево открывается в удобном виде, закрытая остаётся ленивой. Меняет признак `ILazyNodesDataProvider::setExpanded(id, expanded)` (для сервиса — `SystemRouterService::setAlwaysExpanded`), в параметрах узла ему соответствует флажок «Узел всегда открыт». `add()` пишет признак, а `update()` его не трогает: он вызывается и для узлов из результатов поиска, где раскрытие вычислено запросом. Запрос поиска поле не использует — найденные узлы закрыты, предки раскрыты, как и раньше.
- `LazyTreeView` (наследник `QTreeView`) строит дерево на `LazyTreeModel` (`QStandardItemModel`): для ленивого узла добавляется служебная строка-заглушка, при первом `expanded()` она заменяется результатом `ILazyNodesDataProvider::get()`; повторные раскрытия запрос не повторяют. Узел без детей раскрываемого индикатора не имеет.
- Свойства узла (`properties()`) — `QVariantMap`; у каждого свойства есть набор mime-типов (`propertyMimeTypes(name)`, `setPropertyMimeTypes`). В базе они хранятся построчно: `<table>_properties` (`source_id`, `name`, `value` — ключ `(source_id, name)`) и `<table>_properties_mime_types` (`source_id`, `property_name`, `name` — все поля ключ); у `system_router` это `nodes_properties`/`nodes_properties_mime_types`. Колонки `data` в `<table>` нет, отдельных записей-блоков тоже — схему задаёт единственная миграция хранилища. Значение любого свойства хранится текстом прямо в `value`, а тип восстанавливается по mime-типам; порядок mime-типов значим (первый задаёт редактор) и сохраняется порядком вставки строк. `LazyNodesDataProviderDb` читает и пишет свойства сам (запись узла и свойств — одна транзакция, свойства заменяются целиком).
- Редактирование имени завершается в переопределённом `LazyTreeView::closeEditor`: пустое имя у нового узла удаляет его, пустое имя при переименовании откатывается, дубликат имени среди соседей отклоняется; сохранение выполняет поставщик. Временный узел помечается `TreeNodeState::temporary()`.
- Перемещение выполняет `LazyTreeView::moveNode`: сначала `provider->update()` (новый `parent_id`), затем перенос строки в модели через `takeRow`/`insertRow`; при ошибке состояние откатывается. `startDrag` переопределён: базовый `QAbstractItemView` после `InternalMove` вызывает `clearOrRemove()` и повторно удаляет выбранную строку, хотя перемещение уже выполнено в `dropEvent()`. `LazyTreeModel::canDropMimeData` запрещает сброс в заглушку, в недогруженный узел и в собственное поддерево.
- `LazyTreeBuilder::buildFromFlat` строит иерархию из плоского списка `id/parent_id`: узлы с неизвестным родителем и циклы становятся корневыми, порядок соседей сохраняется.
- Глиф узла (`TreeNodeGlyph`, `tree_view/tree_node_glyph.h`) — короткий символ перед именем узла; хранится свойством `glyph` (устаревшее имя — `icon`). `LazyTreeView` рисует его значком элемента (`applyGlyph`, кэш иконок по тексту глифа), а если глиф не назначен — значком `LazyTreeView::defaultGlyph()` (`📄`). Назначение — `setNodeGlyph(id, glyph)` (пустая строка возвращает глиф по умолчанию), чтение — `nodeGlyph(id)`, обновление значка после правки данных — `updateItemGlyph(item)`; `LazyTreeWidget::updateNode` обновляет значок вместе с именем.
- `LazyTreeWidget` — обёртка с поиском (поставщик ищет сам, результат иерархический) и кнопками добавления, удаления, переименования, обновления и возврата из поиска. Для стилей и тестов заданы `objectName` (`LazyTreeWidget`, `LazyTreeSearchEdit`, `LazyTreeAddButton` и т.п.).
- Копирование и вставка узлов (`LazyTreeWidget::copyNodeToClipboard`, `pasteNodeFromClipboard`, `pasteIntoNode`, `canPasteNode`) — общие для любого дерева: пункты контекстного меню «Копировать», «Вставить узел», «Вставить с потомками», «Вставить в текущий узел». Буфер обмена — JSON `{"item":{id,name,properties}}` (`LazyTreeNodeClipboard`, `tree_view/lazy_load/lazy_tree_node_clipboard.*`, mime-тип `application/x-mp-lazy-tree-node+json` и текст); при копировании `properties` пуст (он нужен для параметров, которых нет в базе), при вставке параметры из JSON добавляются и обновляют существующие. Вставка по `id` дублирует запись базы под выбранный узел (значения свойств, включая тексты скриптов, копируются как есть), с потомками — рекурсивно всю ветку; «вставить в текущий узел» заменяет параметры выбранного узла, сохраняя его `id`/`parent_id` (спрашивает подтверждение, если параметры есть: `setConfirmOverwrite`). Узел без `id`, но с `name` создаётся по данным JSON; без `id` и `name` — добавляется без имени и не пишется в базу, пока пользователь не введёт имя. Копия сразу появляется в дереве закрытой (`LazyTreeView::ensureChildrenLoaded`/`revealNode`), дубликат имени среди соседей получает «(копия)».
- Тесты: `TestLazyTreeView` (контракт загрузки, добавление/переименование/удаление/перемещение, builder), `TestLazyTreeWidget` (панель, поиск, обновление), `TestLazyNodesDataProviderDb` (CRUD, свойства, поиск, каскадное удаление), `TestSystemRouter` (узлы, свойства, mime-типы, кнопка редактора, выполнение скрипта с подстановкой параметров узла и переменных-источников `application/x-mp-context-variable-source`, сохранение глифа без перестройки списка свойств), `TestSystemRouterDb` (схема из миграции, свойства узлов в таблицах, команда вывода узлов, скрипт восстановления контекста); каталоги `tests/basewidgets`, `src/Content/DatabaseModule/tests`, `src/Content/SystemRouter/tests`.

#### Пошаговое дерево (`tree_view/drill_down`)

- `DrillDownTree` (наследник `QTreeView`) показывает один уровень дерева плоским списком и проваливается внутрь каталога. Данные — те же узлы `ITreeNode`; поставщик `IDrillDownTreeDataProvider` отдаёт `level(id)` (имя и родитель для перехода вверх) и `children(id)`. Свойство `isDir` отличает каталог от файла, остальные свойства (`sizeText`, `modifiedText`, `type`, `attributes`) выводятся колонками `DrillDownColumn`.
- Колонки задаются `setColumns()`; заголовки — `QHeaderView::Interactive`, ширину можно менять мышью. У `DrillDownColumn` есть `alias` (латиница для скриптов), `visible` и `mandatory`; mandatory-колонка («Имя») не скрывается. Колонка `#` (`DrillDownNodeProperty::index()`) получает номер строки в `DrillDownTreeModel::setNodes()` и пересчитывается после сортировки; сортировка по ней сохраняет текущий порядок. Щелчок по заголовку сортирует по значению колонки (повторный — меняет направление), каталоги всегда остаются выше файлов. Enter активирует каталог или сообщает `nodeActivated` для файла, Backspace поднимает на уровень выше, Tab/Shift+Tab сообщают `panelSwitchRequested`, глиф рисуется из свойства `glyph`. Правая кнопка мыши сообщает `nodeContextMenuRequested`, пустая область — `emptyAreaContextMenuRequested` (меню не зависит от выбора).
- Модель `DrillDownTreeModel` (`QStandardItemModel`) прикрепляет узел к первой колонке через общий `TreeNodeRole`; `refresh()` сохраняет выбранные элементы.

#### Модуль DirectoryExplorer (`src/Content/DirectoryExplorerModule`)

- Внутренний стандарт адресов — `DirectoryAddress` (`models/directory_address.*`): `file:///C:/dir`, `file://server/share` (UNC), `lan://server/share` (`net://` — синоним), `zip://C:/a.zip!/dir`, `http://host/dir`, `https://host/dir`. Разбор принимает обычные пути (`C:\...`, `\\server\share`, относительные) и разрешает их от базового адреса; наружу адрес всегда отдаётся каноническим `toString()`. Схема без зарегистрированного источника и чужие URL (`ftp://`) отклоняются.
- `DirectoryExplorerService` — фасад: `resolve()`, `list()`, `stat()`, `readFile()`, `writeFile()`, `createDirectory()`, `remove()`, `rename()`, `copy()`/`move()` (копирование между источниками через `readFile`/`writeFile`, проверка «каталог внутрь себя» и совпадения источника с назначением). Источники реализуют `IDirectorySource`: `FileDirectorySource` (`file`/`lan`), `ZipDirectorySource` (`zip`, чтение центрального каталога и deflate через ZLIB), `HttpDirectorySource` (`http`/`https`, разбор HTML-индекса, только чтение).
- `DualExplorerDocument` (`documents/`) — две панели `DualExplorerPanel` в `QSplitter`; `SingleExplorerDocument` — та же реализация с одной панелью. Каждая панель: `BreadCrumbsTree` (крошки с первым уровнем-глифом 💻 «Компьютер» и меню дисков, разделителями ▶ и меню соседних каталогов, режим ручного ввода адреса), `DrillDownTree` и строка состояния. На Windows первый уровень — 💻 (accessible name/tooltip «Компьютер»): нажатие открывает список дисков (`C:`, `D:` с метками томов), дальше путь строится по каталогам как обычно; при сужении адресной строки начальные сегменты скрываются в кнопку `...`, глиф 💻 и конец пути остаются видимыми, текущий сегмент сокращается по правому краю; для каждого диска панель помнит последний открытый каталог и при возврате на диск открывает его (если каталог исчез — корень диска); для сетевых путей 💻 также остаётся первым уровнем. Активной всегда является ровно одна панель: Tab, кнопка «Панель» и щелчок в панели переключают её и снимают выделение с неактивной. Показ скрытых элементов — флажок в группе «Вид» панели свойств (Ctrl+H), отдельной кнопки в ленте нет. Лента: группа «Навигация» (назад/вперёд по истории, обновить, вверх, домой, адрес, в двухпанельном — смена панели), «Действия» (редактировать, новая папка, переименовать, удалить, копировать в буфер обмена, вставить из буфера), в двухпанельном ещё «Панели» (переместить/копировать в другую панель). Просмотра отдельно нет: файл всегда открывается в редакторе одной кнопкой; F2 — переименовать, F3/F4 — редактировать, F5 — копировать в буфер, Shift+F5 — в другую панель, F6 — переместить, F7 — создать папку, F8 — удалить, Tab — сменить панель, Ctrl+R — обновить, Ctrl+H — скрытые, Ctrl+L — адрес, Alt+Left/Alt+Right — назад/вперёд по истории.
- Данные панели — `DirectoryTreeDataProvider` (`data_providers/`), реализующий `IDrillDownTreeDataProvider`; скрытые элементы (включая dot-файлы) отбрасываются, пока не включён показ скрытых. Контекстное меню узла дублирует файловые действия ленты (редактировать F4, копирование/перемещение в другую панель Shift+F5/F6, новая папка F7, переименование F2, удаление F8), содержит «Копировать путь», «Копировать имя файла» (только для файла), «Копировать в буфер обмена»/«Вставить из буфера обмена» через `QMimeData` с локальными `QUrl` (обмен с проводником ОС, вставка выполняется через `DirectoryExplorerService::copy`) и «Свойства» (диалог только для чтения). Правый щелчок по пустой области открывает независимое от выбора меню: «Новая папка», «Вставить из буфера обмена», «Обновить».
- Колонки панели настраиваются в группе «Колонки» панели свойств: порядок меняется кнопками ↑/↓, видимость — флажками. Колонка «Имя» обязательна и не скрывается. Ширина колонок меняется мышью (`QHeaderView::Interactive`) и сохраняется при перезаполнении уровня (навигация, сортировка, обновление); сброс к размерам по умолчанию — только при смене набора/порядка колонок. Колонка `#` (`alias=index`) показывает номер строки и пересчитывается после каждой сортировки. У всех колонок есть латинский alias для скриптов: `name`, `index`, `size`, `modified`, `type`, `attributes`; порядок и видимость хранятся в переменной контекста `columns` (JSON-массив `{alias,title,visible}`). У панелей есть alias `left`, `right` (двухпанельный) и `main` (однопанельный), доступные в `panel.alias`/`panel.aliases`. `SingleExplorerDocument` (`xtype=single-explorer`) использует те же группы свойств и переменные `location` (текущий каталог; алиас `path`), `panel.active`, `columns`, `panel.alias`, `panel.aliases`; `directory-explorer action=open, type=single` открывает его, `action=columns` печатает alias/порядок/видимость, `action=navigate, panel=main` навигирует однопанельный документ.
- У каждой панели своя история переходов по каталогам (`goBack`/`goForward`, `canGoBack`/`canGoForward`, сигнал `historyChanged`). История пишется в `DualExplorerPanel::syncFromTree()` при любом успешном переходе (крошки, двойной щелчок, Backspace, ввод адреса), переход назад/вперёд не создаёт новую запись и обрезает ветку вперёд при новом переходе. Глубина задаётся в свойствах документа полем «Глубина истории» (1–1000, по умолчанию 50) и хранится в `history.depth`; кнопки `←`/`→` в группе «Навигация» и Alt+Left/Alt+Right работают с историей активной панели, в переполнении ленты disabled-состояние сохраняется.
- Поиск и подсветка — два независимых действия ленты в группе «Поиск»: 🔍 `search` (Ctrl+F, `search.*`) заменяет список панели найденным, 🖍 `highlight` (Alt+символ, `highlight.*`) только помечает найденное на текущем уровне. Строка поиска одна (`SearchBar`): одновременно открыт ровно один режим, кнопки checkable и показывают его; параметры живут в двух группах панели свойств (`search`/`highlight`), строка запроса — только в строке. `DirectorySearchQuery` содержит `byFiles`/`byDirectories` (по умолчанию `true`), `recursive` есть только у поиска; фильтры типа не мешают рекурсивному обходу заходить в каталоги. Запись `search.visible`/`highlight.visible` в контекст открывает/закрывает строку, остальные `search.*`/`highlight.*` применяются на лету (`applyDocumentVariable`). `DirectorySearchService` (синхронно, панель) и `DirectorySearchOperation` (фоном, документ) проверяют по имени **и файлы, и каталоги**; по содержимому читаются только файлы. Подсветка не меняет адрес: `DualExplorerPanel::highlightEntries()`/`highlightMatches()` передают `DrillDownTree::setHighlightedIds()` адреса найденных элементов. Оба обхода должны совпадать по правилам отбора — это проверяют `testSearchOperationMatchesDirectories`, `testSearchFilesAndDirectoriesFilters` и `testExplorerHighlightIncludesDirectories`.

#### UI-оболочка (Libs/DocumentsUI/ui)

- `MainWindow` (`ui/main_window.*`) — IDE-подобная композиция: слева `DocumentTabsPanel`, в центре `DocumentArea` с `DocumentWidget`, справа `SideHostPanel` + `ActivityBar`, снизу `BottomPanel`. Меню «Файл» и «Вид», статус-бар, `log()`. `MainWindow::openFile()` ищет уже открытый файл по переменной контекста `path`, а если не нашёл — открывает `NewDocumentDialog` с фильтром «переменные документа / точное совпадение» по `path`; `path` заполняется путём файла заранее (`NewDocumentDialog::setVariableValues`), поэтому виден в диалоге и его можно изменить. Тот же путь работает для файла, брошенного мышью в область документов: `DocumentArea` принимает сброс локальных файлов и эмитит `fileDropped(path)` → `MainWindow::openFile()`. Проверка «файл можно запустить» (как в проводнике — запуск вместо открытия) при сбросе не выполняется: диалог открывается для любого файла; за одно перетаскивание обрабатывается первый локальный файл.
- Единый менеджмент зон: `createWidget(id, WidgetKind{Document, BottomPanel, SidePanel}, title, glyph, factory, tooltip, type, creatorContext, variables)`, `widget`, `widgetKind`, `widgetTitle`, `widgetType`, `widgetIds([kind])`, `showWidget`, `closeWidget`. Повторный id активирует существующий виджет (фабрика не вызывается), `MainWindow` сам регистрируется в `DocumentsUiController::setMainWindow()` из `CommandContext`.
- Регистрация панелей: `registerSidePanel(id, glyph, title, widget, tooltip, type)` и `registerBottomPanel(...)` автоматически добавляют кнопку в Activity Bar, пункт меню «Вид» и вкладку. Управление — `show/hide/toggleSidePanel`, `showBottomPanel`, `unregisterBottomPanel`/`unregisterSidePanel`.
- `WidgetZoneCommand` (`Libs/DocumentsUI/commands/widget_zone_command.*`) — UI-команда для одной зоны: `action=create|show|close|list`. Создаёт виджет через `WidgetRegistry::build()` с `WidgetBuildHandler` (parent — окно, context — контекст команды), без `id` генерирует UUID; id из другой зоны отклоняется. Параметры команды, кроме служебных (`action`, `target`, `id`, `name`, `title`, `glyph`, `tooltip`), становятся переменными контекста документа. Экземпляры регистрируются как команды `documents`, `info-panels`, `side-panels`.
- `CommandConsole` (`ui/command_console.*`) — консоль команд: история ввода, выбор контекста, рендер `outputRequested` по mime-типу; в текущей оболочке это нижняя панель `console` (в старой `LauncherMainFrame` — отдельное окно с Ctrl + обратная кавычка).
- `PropertiesPanel` — свойства активного документа, сгруппированные (`PropertiesGroupWidget`, `Libs/BaseWidgets/properties/properties_group_widget.*`): `document` («Свойства документа» — `createPropertiesEditor()` и вложенные группы `createPropertyGroups()`, например `search`), `tab` («Свойства вкладки» — `createTabPropertiesEditor()`: заголовок, значок, `TabColorEditor`, тип, изменённость) и `context` («Параметры контекста» — имя контекста только для чтения с копированием и вложенная группа `context.variables`, которая строится лениво при первом раскрытии). API панели: `setDocument`, `revealGroup(id)`, `isGroupExpanded(id)`, `groupIds()`, сигнал `groupExpanded(id)`; состояние раскрытия переживает перестройку. `DocumentWidget::showProperties(groupId)` и `MainWindow::showDocumentProperties(doc, groupId)` показывают панель и раскрывают группу с предками — это использует значок свойств у кнопки ленты. Переменные контекста обновляются по `CommandContext::variableChanged`; в группе `context.variables` сначала идут собственные переменные текущего контекста, затем унаследованные — по цепочке родителей до глобального. Списки свойств внутри групп создаются с `PropertiesListWidget::setScrollable(false)`: без собственного вертикального скролла, прокручивается вся панель. При раскрытии группы позиция прокрутки сохраняется (`PropertiesGroupWidget::setExpanded` восстанавливает её после перестройки раскладки), а галочка `Изменён` в свойствах вкладки обновляется по `modifiedChanged` и остаётся видимой (включена, но прозрачна для мыши). В заголовке панели, левее «Обновить», кнопка сохранения состояния документа в узел (`💾`, `PropertiesSaveNodeButton`). Копирование и вставка узла остаются программным API (`nodeClipboardJson`/`copyNodeToClipboard`/`pasteNodeFromClipboard`, сигнал `errorOccurred`), отдельных кнопок в заголовке нет. Копирование собирает JSON узла из **всех собственных переменных контекста** документа (состояние сохраняется целиком), но маркер `application/x-mp-context-variable` (переменная восстанавливается при выполнении узла) получают только переменные **метаданных типа документа** (`IDocumentMetadata::variables`) и глиф `glyph` (он сохраняется всегда, даже если его нет в метаданных; пустой не пишется). Перед сборкой вызывается `flushDocumentVariables()`, поэтому в JSON попадает актуальное состояние полей. Дополнительно пишутся параметры `restore-context` (`IDocumentStateClipboard`, реализация `SystemRouterDocumentStateClipboard` в SystemRouter; текст скрипта `variable action=set-many, context={{destination-context-name}}`) и `destination-context-name` (mime `application/x-mp-context-variable-source`, значение `documents.active.context`); вставка обновляет переменные контекста из JSON, параметры узла пропускает; подробнее — `docs/documents/README.md`.
- `WidgetRegistry` (`Libs/DocumentsUI/scripting/widgets/widget_registry.*`) — реестр фабрик виджетов по строковому `type` (`WidgetFactory` + `WidgetTypeHandler`), задел под декларативный UI.
- Вспомогательные: `ActivityBar` (кнопки, позиции top/bottom, auto-hide), `SideHostPanel` (хост правых панелей), `DocumentTabsPanel` (вкладки; контекстное меню вкладки: «Закрыть все вкладки», «Закрыть вкладку», «Закрыть все вкладки, кроме текущей», а также подменю «Копировать значение переменной» и «Копировать имя переменной»; переменные идут в порядке панели свойств — собственные, затем унаследованные; закрытие всех/остальных выполняет `DocumentArea::closeAll`/`closeOthers`), `DocumentArea` (коллекция документов, `closeAll`, `closeOthers`; принимает сброс локальных файлов и эмитит `fileDropped(path)`), `BottomPanel` (сворачивание), `GlyphToolButton`, `NameSelectDialog`, `NewDocumentDialog` (`ui/main_window/`: выбор типа документа, параметры `name`/`glyph`/`title`/`color` и переменные типа из `IDocumentMetadata`, редактируемые через `PropertiesListWidget`; поиск по классу/xtype или по именам переменных метаданных, кнопка `⚙` справа от поля задаёт поле поиска и режим «по вхождению»/«точное совпадение»; `setSearchFilter()` используется открытием файла для поиска `path`; цвет вкладки выбирается `TabColorEditor` и попадает в `variables()` переменной `color`, `documentColor()` отдаёт его отдельно; кнопки `+`/`−` добавляют и удаляют параметры, кнопка «Mime-типы…» меняет набор через общий `PropertyDescriptorDialog` (`Libs/BaseWidgets/properties`), при добавлении можно отметить несколько mime-типов (по умолчанию обычный текст), редактор значения выбирается по основному mime-типу; `variables()` и `variableMimeTypes()` отдают значения и наборы типов для контекста нового документа).
- **Контент документа не растягивает и не перемещает главное окно.** `DocumentArea`, `SideHostPanel` и `BottomPanel` задают своим стекам явный минимум `1×1`, поэтому минимум страницы (длинная строка, широкий редактор) не доходит до `QMainWindow`; не поместившийся контент обрезается. В документе длинные строки показываются сокращённо (`QFontMetrics::elidedText`, `ElideMiddle`) с полным значением в подсказке, а ширинозависимые поля не запрашивают ширину по содержимому (`QSizePolicy::Ignored` по горизонтали). Проверяется `TestUiZones::documentContentDoesNotStretchWindow`.

#### Окна MDI (legacy) и управление зонами

- Управление документами и панелями вынесено в UI-слой: `MainWindow` хранит все созданные виджеты по id и умеет `createWidget`/`showWidget`/`closeWidget`; `DocumentsUiController::mainWindow()` отдаёт активную оболочку, поэтому командам не нужны Launcher-контроллеры.
- Команды `documents`, `info-panels`, `side-panels` (`WidgetZoneCommand` в `Libs/DocumentsUI/commands`) заменяют прежнюю команду `windows` и не дублируют друг друга: каждая управляет одной зоной.
- `MdiChildWindow` (`Libs/Engine/mdi_child_window.*`), `MdiArea` (`Libs/BaseWidgets/mdi_area.*`), `WindowsBuilder` (`src/Launcher/windows_builder.*`), `WindowsController` (`src/Launcher/controllers/windows_controller.*`) и окна `src/Launcher/windows/*` — legacy-оболочка на `QMdiArea`. Старая команда `windows` и её обработчики удалены; legacy-классы остаются только для `main_frame.*`, который не используется текущим запуском.
- `Controllers` — агрегатор `WindowsController` + `ActionPanelController`; доступ — `ApplicationController::controllers()`; для новых окон/панелей используйте `MainWindow` и `WidgetRegistry`.

#### Конфигурации, темы и декларативный UI

- `bootstrap.yaml`: `appearance.theme`, `appearance.application.name`, `appearance.application.viewport.xtype` (значения по умолчанию для профиля), `database-types.items` (только перечисление типов); описание типа — `database_types/<name>.yaml` (`encrypted`, `wal.{checkInterval,maxSizeMb}`, `migrations`); парсится `BootstrapConfig::loadBootstrap()`, блок `appearance` — в `Config::appearance` (`Appearance`), типы — в `Config::databaseTypes` (`DatabaseType`), системные алиасы — в `Config::databases`. Секция `database-types` превращается в контексты `.database.types.<name>` через `BootstrapContextBuilder`.
- Тема: `assets/themes/{theme}/palette.yaml` (иерархия `QPalette`: `palette`, `base`, `colors.{Role}.{Active|Inactive|Disabled}.value` + `modifiers`), `stylesheets/index.yaml` (список qss, например `base.qss`) и `documents.yaml` (оформление вкладок документов в привязке к классу документа или `xtype`: `tabs.colors` + `tabs.glyphs` и запасные `tabs.default` + `tabs.defaultGlyph`, см. `DocumentTabTheme`). `ThemeManager` объединяет qss и определяет схему, `PaletteParser` строит `QPalette`. Каталог активной темы публикуется в `Resources` как `path.theme`, а `DocumentTabsPanel` читает из него `documents.yaml` при создании и передаёт документу стандартный глиф (`DocumentWidget::setThemeGlyph`). Стандартные глифы типов больше не задаются в `WidgetRegistry::registerFactory` — только тема.
- Стили виджетов не задаются в коде: `setStyleSheet` в модулях и `Libs` не используется. Вместо этого виджету даётся `setObjectName`, а правила лежат в файлах темы, сгруппированных по контроллам: `base.qss` (общие элементы), `editor.qss`, `console.qss`, `properties.qss`, `fetch-api.qss`, `users.qss`, `database-backup.qss`. Порядок подключения задаёт `index.yaml`; файл, подключённый позже, переопределяет совпадающие правила. Динамические состояния (`state="success"/"error"`, `readOnlyEditor="true"`) задаются через `setProperty` + `style()->unpolish/polish`. HTML-оформление вывода консоли — отдельный `stylesheets/console-document.css` (CSS для `QTextDocument::setDefaultStyleSheet`, не QSS).
- `applications/{name}/main.yaml` — декларация UI приложения. Правила загрузки (`ClassManager`):
  - `define` — объявление класса виджета: `name` (полное имя), `extends` (базовый класс), `xtype` (псевдоним), `title`, `content`;
  - `requires` (массив) — подключаемые yaml-классы: путь строится по полному имени (`Common.Viewport.MapsForm` → `applications/{name}/Common/Viewport/MapsForm.yaml`), их `xtype` видны в текущем описании;
  - если файл базового/запрошенного класса не найден, имя считается нативным классом из `WidgetRegistry` (`Viewport.MainForm`, `console`, `explorer` и т.п.);
  - наследование: блоки дочернего класса перетирают базовые; мапы сливаются по ключам, последовательности — по идентичности элемента (ключ одноэлементной мапы, иначе `name`, иначе `xtype`), лишние элементы базы сохраняются;
  - `content` вьюпорта: блоки `bottombar`/`sidebar` с `default` и списком `content`; элемент панели — `xtype`, `name`, `glyph`, `title`, `tooltip`; панели создаются через `WidgetRegistry::build()` и регистрируются `MainWindow::registerSidePanel`/`registerBottomPanel`;
  - `content.documents` — документы, открываемые при загрузке: `showTabs` (`true` по умолчанию — панель открытых документов слева) и `content` со списком документов в том же формате, что у панелей; элементы создаются `MainWindow::createWidget(..., WidgetKind::Document, ...)` через `WidgetRegistry::build()`;
  - `delete: true` у `bottombar`/`sidebar` — зона не создаётся: `ClassManager` передаёт флаги фабрике вьюпорта (`WidgetBuildHandler::options`, ключи `bottombar.delete`/`sidebar.delete`), `MainWindow::Options::fromBuildOptions()` превращает их в `MainWindow::Options`, а любая попытка добавить виджет в удалённую зону (yaml, команда зоны, код) пишет `qWarning()` и отклоняется (`MainWindow::isZoneEnabled()`);
  - `ClassManager::createViewport()` строит вьюпорт по `appearance.application.viewport.xtype`; если описание не читается или класс не зарегистрирован, `Application` откатывается на `MainWindow` со встроенными панелями.
- `dataflow/*.yaml` и `Libs/Engine/scripting/dataflow/README.DataFlow.md` — спецификация DSL графов обработки данных (реестр процессоров, `entrypoints`, `nodes`/`inputs`/`outputs`, `policy`: executor/backpressure/priority). Реализации нет, `Configurations/dataflow/palette.yaml` пуст.

#### Точки расширения

1. Команда: наследник `ICommand` → регистрация в `ApplicationController::initContext()`.
2. Сервис/провайдер: интерфейс `I*` в модуле → фабрика в `ServicesFactory` (`src/Launcher/services.cpp`).
3. Виджет в зоне: зарегистрировать тип в `WidgetsBuilder` (`registry->registerFactory({className, xtype, singletone[, title[, rule]]}, factory)`) → `documents`/`info-panels`/`side-panels action=create, target=<xtype>[, id=<id>]`; без `id` создаётся UUID, повторный `id` активирует существующий виджет; для `singletone` id всегда равен `xtype`. Стандартные глиф и цвет вкладки задаёт тема (`assets/themes/{theme}/documents.yaml`), а не регистрация.
4. Панель: `MainWindow::registerSidePanel` / `MainWindow::registerBottomPanel`.
5. Модуль: каталог `src/Content/{Module}` с целью `RedComplex<Module>` по образцу существующих → `add_subdirectory` в `src/Content/CMakeLists.txt` → линковка в `src/Launcher/CMakeLists.txt`.
6. Тема: каталог `assets/themes/{name}` с `palette.yaml`, `stylesheets/index.yaml`, `documents.yaml` (оформление вкладок документов) и `highlighting.yaml` (только цвета и начертания подсветки), имя — в `bootstrap.yaml`.
7. Подсветка/форматтер: цвета — в теме (`highlighting.yaml` + необязательные файлы `highlighting/*.yaml`), правила разбора — только в базе данных типа `text_chunks` (`data/text_chunks.db`, таблицы `languages` и `rules`; начальный набор создают миграции, YAML-файлов с правилами нет). Сложные языки (вложенные блоки, динамические участки) обслуживает встроенный обработчик (`handler: markdown|html` по id языка), собственный — наследник `IHighlightHandler`, подключается в `LanguageService`. Языки добавляет, изменяет и удаляет документ `text-chunks` — изменения сразу пишутся в базу. Язык ↔ файл (расширение, полное имя, mime-тип) и связь с форматтером ведёт `LanguageService`. Форматтер — наследник `FormatterPlugin`/`FormatterPluginAsync` в `FormatterPluginManager`.
8. Класс виджета для yaml: `WidgetsBuilder` (`src/Launcher/widgets_builder.cpp`) → `registry->registerFactory({className, xtype, singletone[, title[, rule]]}, factory)`; фабрика получает `WidgetBuildHandler` (`name`, `title`, `parent`, `options`, `context`) и возвращает `QWidget*`.

#### Соглашения по слоям

- `Libs/Base`, `Libs/Resources`, `Libs/Graphics` не зависят от `Engine` и `Content`.
- `Engine` не знает о конкретных модулях и о UI: команды, сервисы и окна связываются в `Launcher`; весь пользовательский интерфейс живёт в `DocumentsUI`.
- Модуль предоставляет команды и сервисы, но не строит главное окно и не создаёт чужие сервисы.
- Межмодульное взаимодействие — через `ServicesRegistry` (типы) и `CommandContext` (параметры и состояние), а не прямыми включениями чужих реализаций.

#### Переходные состояния и ограничения

- `src/Launcher/main_frame.*` (`LauncherMainFrame`) — старая оболочка на `MdiArea`, не используется текущим `main.cpp`; при доработке UI ориентируйтесь на `Libs/DocumentsUI/ui/main_window`.
- `src/Legacy/**` не входит в сборку — источник решений для возврата (инвентари, экипировка, карты, текстуры, материалы, персонажи, старые окна и виджеты).
- `Libs/DataFormat` — legacy-слой чтения форматов Fallout 2 (`.dat`, `.frm`, `.pro`, `.int`, `.msg`, `.map`, `.pal` и др.), новый код на него не опирается. `Libs/DataStream` — рабочий слой бинарного чтения (`FileReader`, `DataStream*`) и виртуального текстового буфера (`paged_text`), используемый редактором и доступный другим модулям/командам.
- `DatabasesService::reloadAliases()` (синоним `reloadDatabases()`) закрывает открытые соединения и перечитывает типы и реестр баз.
- `DataFlow` — только спецификация; графы обработки ещё не исполняются. `ClassManager` применяет `content` только к `MainWindow` (`documents`/`bottombar`/`sidebar`); вложенный `content` произвольных виджетов пока не разбирается.
- Команды получают параметры только из контекста: `ICommand::execute(std::shared_ptr<CommandContext>)`. Контекст команды создаётся `CommandProcessor` на каждый вызов (см. «Команды и контексты»); виджет, созданный командой зоны, получает этот контекст через `WidgetBuildHandler::context`. `Instruction` и `ScriptProgram` удалены: их заменили контекст команды и `ParserCommand`.
- `BootstrapContextBuilder::reload()` идемпотентен: при повторном вызове переиспользует существующие контексты `.database.types.*`, обновляет значения и отпускает типы, удалённые из конфигурации (контексты остаются в дереве `CommandController` до своего разрушения).

#### Ключевые компоненты

**Запуск и команды**

- `Application` (`Libs/DocumentsUI/application.*`) — GUI-цикл: `run()`, настройка Qt/OpenGL, `setupResources()`, `registerTypes()`, применение темы (`ThemeManager`/`PaletteParser`), создание главного окна; фатальные ошибки — `qFatal()`.
- `LauncherApplication` (`src/Launcher/main.cpp`) — метаданные приложения (`Hash2000` / `ru.hash2000` / `red-complex`) и сборка `ApplicationController` в `buildCommandController()`.
- `ApplicationController` (`src/Launcher/app_controller.*`) — наследник `DocumentsUiController`: `CommandProcessor`, `Controllers`, ленивая `ServicesRegistry`; `initContext()` регистрирует `help`, `echo`, `variables`, `variable`, `buffers`, `documents`, `info-panels`, `side-panels`, `users`, `fetch-api`, `buffer`, `buffer-cursor`, `buffer-edit`, `buffer-read`.
- `CommandController` (`Libs/Engine/scripting/command_controller.*`) — глобальный контекст, `Resources`, `SystemOptionsRegistry`, `execute*`, `print*`, сигналы `outputRequested`, `commandExecuted`, `commandFailed`; `DocumentsUiController` (`Libs/DocumentsUI/documents_ui_controller.*`) добавляет `WidgetRegistry` и активное окно.
- `CommandProcessor`, `CommandContext`, `ContextBuffer`, `ICommand`, `ParserCommand` — см. раздел «Команды и контексты»; `ContextBuffer` (`scripting/command_context/context_buffer.*`) — именованный буфер контекста.

**Парсер**

- `SourceCursor`, `IParser`, `IAst`/`AstBase` (`scripting/parser/`).
- `parser/base/*`: `ParserValue`, `ParserNumber`, `ParserVariable`, `ParserAttributesCollection`, `ParserAttribute`, `ParserInclude`, `ParserBindings`, `ParserIdentifiersSpace`, `ParserPass`; `parser/commands/ParserCommand`.
- `scripting/parser/README.md` — синтаксис DSL.

**Сервисы**

- `ServicesRegistry`, `IServicesFactory`/`LazyPtr` (`Libs/Engine/services/*`).
- `Services`/`ServicesFactory` (`src/Launcher/services.*`) — единственная точка регистрации сервисов и провайдеров.

**Ресурсы, профиль, БД**

- `Resources`, `VariablesContext`, `DirectoriesContext` (`Libs/Resources`), `Profile`, `Profiles` (`Libs/Engine/profiles`, `Libs/Resources/profiles`).
- `BootstrapManager`, `BootstrapConfig` (`Libs/Engine/scripting/bootstrap`).
- `DatabasesService` (`Content/DatabaseModule/services/databases_service.*`).
- `SQLiteConnection`, `SQLiteReader`, `MigrationManager`/`Migration`, `SQLiteWalManager` (`Libs/Resources/db/sqlite`).
- Описания типов баз — `Configurations/database_types/<тип>.yaml`, список — `bootstrap.yaml` (`database-types.items`); файлы миграций — `Configurations/database_types/migrations/<тип>`; детали в `src/Configurations/database_types/README.md`.

**Bootstrap и темы**

- `BootstrapManager` (`scripting/bootstrap/bootstrap_manager.*`) — `config()` (загруженный `bootstrap.yaml`), профиль и проверка каталога темы; палитру и stylesheet применяет `Application` в DocumentsUI. `BootstrapConfig::loadBootstrap()` (`bootstrap_config.h`).
- `BootstrapContextBuilder` (`scripting/bootstrap/bootstrap_context_builder.*`) — контексты `.database.types.<name>` с переменными `description`, `encrypted`, `wal.checkInterval`, `wal.maxSizeMb` и списком `migrations`; режим типов — `ReadOnly`, `reload()` идемпотентен и обновляет значения.
- `ThemeManager`, `PaletteParser` (`Libs/DocumentsUI/themes/*`).

**Декларативный UI**

- `ClassManager` (`Libs/DocumentsUI/scripting/application/class_manager.*`) — загрузка `main.yaml`, разрешение `extends`/`requires`, слияние `content`, создание вьюпорта и панелей.
- `WidgetsBuilder` (`src/Launcher/widgets_builder.*`) — регистрация нативных классов: `System.Viewport.MainForm`/`mainform`, `System.Panels.ConsolePanel`/`console`, `System.Panels.Properties`/`properties`, `System.Panels.Explorer`/`explorer`, `System.Panels.Panel`/`panel`, `Content.Users.*`/`user-login`/`user-register`/`user-profile`, `Content.FetchApi.*`/`fetch-api`/`fetch-api-queries-tree`, `Content.SystemRouter.SystemRouterTree`/`system-router`, `Content.SystemRouter.SystemRouterNodeView`/`system-router-node-view`, `Content.TextEditor.PagedText`/`text-editor`, `Launcher.WarmupWidget`/`warmup`.
- `WidgetRegistry` (`Libs/DocumentsUI/scripting/widgets/widget_registry.*`) — `registerFactory(WidgetTypeHandler{className, xtype, singletone[, title[, rule]]}, factory)`, `types()`/`typeInfo()` для списка типов и значений по умолчанию, `documentId(type, id)` для имени документа (у `singletone` — `xtype`), `registerDocumentMetadata(className, IDocumentMetadata)`/`documentMetadata(type)` для обязательных переменных типа (поиск по xtype или классу), `build(type, WidgetBuildHandler)` — возвращает `DocumentWidget*` (результат фабрики оборачивается в `DocumentWidgetStub`) и `buildWidget(type, handler)` — сырой виджет для вьюпорта; `WidgetBuildHandler` передаёт `name`, `title`, `parent`, `options`, `context`.

**Оболочка**

- `MainWindow`, `ActivityBar`, `SideHostPanel`, `DocumentTabsPanel`, `DocumentArea`, `DocumentWidget`, `DocumentWidgetStub`, `PropertiesPanel`, `BottomPanel`, `CommandConsole`, `WidgetRegistry`(`Libs/DocumentsUI/scripting/widgets/widget_registry.*`), `GlyphToolButton`, `NameSelectDialog`, `NewDocumentDialog` (`Libs/DocumentsUI/ui/main_window/*`).

**Окна MDI (legacy), зоны и контроллеры**

- `MdiChildWindow` (`Libs/Engine/mdi_child_window.*`), `MdiArea` (`Libs/BaseWidgets/mdi_area.*`).
- `WindowsController` (`src/Launcher/controllers/windows_controller.*`), `WindowsBuilder` (`src/Launcher/windows_builder.*`), `Controllers` (`src/Launcher/controllers.*`) — legacy, не используются командами зон.
- `ActionPanelController`, `ActionButtonConfig` (`src/Launcher/controllers/action_panel_controller.*`, `action_button_config.h`).
- `WidgetZoneCommand` (`Libs/DocumentsUI/commands/widget_zone_command.*`); команды `documents`, `info-panels`, `side-panels`.

**Модули**

- ConsoleModule: `HelpCommand`, `EchoCommand` (`Content/ConsoleModule/commands`).
- DatabaseModule: `DatabasesService` (реестр баз: тип + путь, `connection(имя)`, `connection(тип, путь)`, `databases`, `createDatabase`/`copyDatabase`/`removeDatabase`, `databasePath`/`closeDatabase`/`verifyDatabaseFile`), `DatabaseBackupService` (`services/`, копии и восстановление файлов баз из реестра), `DatabaseBackupWidget` (`widgets/`, список баз и копий), `DatabaseBackupDocument` + `DatabaseBackupDocumentMetadata` (`documents/`, xtype `database-backup`, выбранная база в переменной `store`), `LazyNodesDataProviderDb` (`data_providers/`, типовое дерево id/parent_id/name/expanded и таблицы свойств `<table>_properties`/`<table>_properties_mime_types`, значения пишутся текстом), тесты `TestDatabasesService`, `TestDatabaseBackup`, `TestLazyNodesDataProviderDb` (`src/Content/DatabaseModule/tests`).
- UsersModule: `UsersService`, `UsersRegistryService`, `UsersRegistryDataProviderDb`, `User`/`UserData`/`UserView`, `LoginWidget`/`LoginDocument`, `RegisterWidget`/`RegisterDocument`, `UserWidget`/`UserDocument`, `crypto_extensions` (BIP-39-сид, соль, ключи БД).
- FetchApiModule: `FetchApiService`, `FetchApiHeadersService` (`services/`, справочник известных заголовков в таблице `headers` базы `fetch_api`; без базы — `FetchApiHeaders::standard()`), `FetchApiHeader`, `FetchApiOpt`, `FetchApiWidget`/`FetchApiDocument`, `FetchApiDocumentMetadata`, `FetchHeaderDialog` (`widgets/`, диалог по «+» в заголовках), `FetchApiCommand`. Ответ показывается в `PagedTextEditor` только для чтения: текст декодируется по `charset` из `Content-Type`, язык подсветки — по mime-типу (`FetchApiResult::text()/mimeType()/charset()`, `FetchApiWidget::setLanguageService`); без `Content-Type` — обычный текст. Текстовый вид редактора пар/заголовков (`KeyValueEditorWidget`) — тот же text-editor, формат `имя: значение` (`//` — выключен, `<p>…</p>` — описание), имя может содержать `[0]` и точки. Заголовки: кнопка «+» открывает `FetchHeaderDialog` (список из базы `fetch_api`, добавление своего заголовка сохраняется в базу). Переменные запроса (`location`, `method`, `body`, `params`, `headers`, `ssl-policy`, `ssl-ca-file`, `handler`, `timeout-ms`, `connection-timeout-ms`, `verbose`) — это и поля редактора, и состояние документа: `headers` — всегда заголовки запроса (`FetchApiVariables::kHeaders`), заголовки ответа пишутся отдельно в `response-headers`; `location` — только ввод пользователя, ответ и параметры его не меняют; собранный запрос (метод, URL с query, заголовки, тело) пишется в `request`, адрес ответа — в `response-url` (`url` — устаревший алиас). Тайм-аут ответа (`timeout-ms`, 0 — бесконечно) ставится через `QNetworkRequest::setTransferTimeout`, тайм-аут подключения (`connection-timeout-ms`) — отдельным `QTimer` до `requestSent`; `verbose` включает лог запроса/ответа. `show-editor=true` у команды открывает отдельный документ `text-editor` через систему команд.
- SystemRouter: `SystemRouterDataProviderDb` (`data_providers/`, узлы на `SystemRouterDataNode`), `SystemRouterService` (`services/`, узлы), `SystemRouterScript` (`models/system_router_script.*`, сборка скриптов из свойств: `forNode` — preview-скрипты узла с текстом как он сохранён, `execute` — переносит параметры узла (`application/x-mp-command-parameter`, `application/x-mp-context-variable`, а для `application/x-mp-context-variable-source` — значение переменной контекста) в контекст выполнения и запускает скрипт; подстановку `{{имя}}` делает `CommandProcessor`), `SystemRouterTreeWidget` (`widgets/`, «Свойства…» в контекстном меню), `SystemRouterScriptDialog` (`widgets/`, выбор скрипта), `SystemRouterTreeDocument` (`documents/`, комбо выбора базы типа `system_router` и кнопка «Управление базами маршрутизации», активация узла (двойной щелчок/Enter) открывает документ просмотра — и для узла без параметров, только с заголовком; дерево разворачивается стрелкой/клавиатурой), `SystemRouterNodeViewDocument` (`documents/`, один документ на узел в двух режимах: двойной щелчок/Enter/«Просмотр…» — только чтение, «Свойства…» и кнопка ✎ в заголовке — редактирование; заголовок вкладки «Просмотр: имя»/«Редактирование: имя», режим хранится в переменной `edit`; у параметра кнопки запуска (у команды, перед именем), копирования имени (сразу за именем), рамка с кнопками изменения/удаления левее копирования значения и копирование значения/сворачивание справа; в режиме правки внизу списка кнопка `+`, в шапке «Узел всегда открыт» (поле `expanded`) и поле «Глиф» (свойство `glyph`); правки сразу сохраняются через `SystemRouterService::updateItem`/`setAlwaysExpanded`, при ошибке откатываются), `SystemRouterParameterDialog` (`widgets/`, общий диалог добавления и изменения параметра: имя, mime-типы через `PropertyDescriptorDialog` с предложением служебных маркировок маршрутизатора и языков `highlighting`, значение в `PagedTextEditor`; пустое и занятое имя отклоняются), `SystemRouterDatabasesDocument`/`SystemRouterDatabasesWidget` (`documents/`, `widgets/`, список баз типа `system_router`, создание/копирование/удаление), `SystemRouterRoutesCommand` (`commands/`, выводит в консоль таблицу всех `nodes`), тесты `TestSystemRouter` и `TestSystemRouterDb` (`tests/`). Тип — `system_router`; баз этого типа может быть несколько (комбо в панели и документ «Управление базами маршрутизации»). Схема — только таблицы `nodes`, `nodes_properties`, `nodes_properties_mime_types`; её создаёт единственная миграция в `Configurations/database_types/migrations/system_router`.
- MessagerModule: `MessagesDataProviderDb`, `IMessagesDataProvider`, `Message`.
- TextEditorModule (xtype `text-editor`; виджеты редактора живут в `BaseWidgets/editor`): `PagedTextDocument` (`documents/`, обёртка-документ: лента управления, путь и сохранение; путь хранится в переменной контекста `path` (её второе имя — алиас `location`; `title` — имя файла из `path`), читается при привязке контекста и обновляется при открытии/сохранении; режим `data`: данные берутся из переменной `data`, при наличии файла источник истины — файл, после сохранения обновляется `data`, при `path` пишется и файл, в конце отправляется `document.save.complete`; глобальные параметры `documents.text.tab.spaces`/`tab.edit`/`tab.save` и `documents.text.navigation` задают ширину отступа, стратегию Tab и сохранения, а также стратегию `Ctrl+Left/Right`; стратегии навигации живут в `TextNavigationStrategyRegistry` (`BaseWidgets/editor/navigation`), Tab-режимы и конверсия ведущих табов — в `BaseWidgets/extensions/text_edit_extensions.*`), `PagedTextDocumentMetadata` (`documents/`, обязательные переменные класса для `WidgetRegistry`), `PagedTextEditor` (`widgets/`, единственный текстовый редактор: виртуальный буфер больших файлов — просмотр, правка без файла, undo/redo, сохранение, файл подкачки, поиск, многокурсорность; для встраивания даёт `setText`/`text`/`setPlaceholderText`/`setContentType`/`markContentSaved` и сигнал `contentChanged`), `SearchBar` + `EncodingDialog` + `EditorEncodings` (`widgets/`, строка поиска, диалог кодировки и общий список кодировок), `Highlighter`, `SimpleHighlightRules` + `HighlightTheme` + `IHighlightHandler` (`SimpleRuleHighlightHandler`, `MarkdownHighlightHandler`, `HtmlHighlightHandler`) + `LanguageService` (языки, правила и стили), `FormatterPlugin`/`FormatterPluginAsync` + `FormatterPluginManager` + `ExternalCliFormatterPlugin`, `LanguageInfo`, документ `HighlightingRulesDocument` (пользовательские варианты подсветки); команды буферов контекста `buffer`, `buffer-cursor`, `buffer-edit`, `buffer-read` (`commands/`, работают с `ContextBuffer`; список действий — в разделе «Команды и контексты»); документ `PagedTextDocument` при привязке контекста ищет буфер `data` и передаёт его редактору через `IPagedTextBuffer` (`PagedTextEditor::attachBuffer`): первый документ становится писателем, остальные подключаются только для чтения; кнопки 🔓 «Получить доступ»/🔒 «Вернуть буфер» в ленте «Правка» запрашивают и отдают доступ, изменения писателя приходят читателям через `IPagedTextBufferObserver` без второй копии страниц; у кнопки 📂 меню «Открыть файл…»/«Открыть буфер» (список видимых буферов), у кнопки 💾 меню «Сохранить как…»/«Сохранить в другой буфер…»; сохранение общего буфера без `path` фиксирует содержимое в буфере, с `path` — пишет файл и отключает документ от контекста (`PagedTextDocument::openBuffer`/`saveToBuffer`, `PagedTextEditor::copyToBuffer`).
- Поиск в документе редактора: строка `SearchBar` (`BaseWidgets/editor/widgets/search_bar.*`) живёт между лентой и `PagedTextEditor` и не перекрывает текст; совпадения считает `PagedSearch` в фоне по снимку буфера (поэтому учитываются и несохранённые правки), счётчик полный, а подсвечиваются только видимые вхождения в `PagedTextRenderer`. На панели: поле запроса, счётчик `N/M`, переходы `↑`/`↓`, закрытие `✕`; `Enter` — следующее совпадение, `Shift+Enter` — предыдущее, `Esc` — закрыть. Лента (`DocumentRibbon` из `Libs/BaseWidgets/ribbon/`) содержит только функции: «Файл» (новый/открыть/сохранить/перечитать), «Правка» (отмена, повтор, буфер обмена, форматирование, подсветка, доступ к общему буферу) и «Поиск» (`🔍` показать/скрыть панель). Параметры поиска — группа `search` («Параметры поиска») в панели «Свойства»: учёт регистра; значок свойств у кнопки поиска раскрывает эту группу (`showProperties("search")`). Язык подсветки и размер шрифта — параметры документа в группе «Свойства документа». Переход к совпадению ставит курсор в его начало и прокручивает к нему вид.
- Подсветка разделена на три части. Цвета — в теме: `assets/themes/{theme}/highlighting.yaml` (общие группы `styles`: `foreground`/`background`/`bold`/`italic`/`underline`/`strikeout`/`pointSize`/`fontFamily`) и необязательные файлы `highlighting/*.yaml` с частными вариантами (`languages: {markdown: {heading1: ...}}`); группа ищется как `{язык}.{группа}`, затем `{группа}`. Правила разбора — в базе данных типа `text_chunks` (`data/text_chunks.db`, таблицы `languages` и `rules`; начальный набор создают миграции `Configurations/database_types/text_chunks.yaml`: базовая схема и добавление популярных форматов; YAML-файлов с правилами больше нет). В простых правилах нет вложенных языков и динамических блоков (`embeddedBlocks` удалён). `SimpleHighlightRules` хранит простые правила и после загрузки ссылается на готовые форматы темы. Сложные языки — встроенные обработчики `MarkdownHighlightHandler` (блоки кода ``` с языком) и `HtmlHighlightHandler` (комментарии, CDATA, серверные вставки, многострочные теги, содержимое `script`/`style`) в `highlights/handlers`; они делегируют подсветку вложенного языка через `LanguageService`. `LanguageService(Resources*)` получает правила из `ILanguageDefinitionProvider` (в приложении — `LanguageDbProvider` над базой `text_chunks`), владеет языками и обработчиками, ищет язык по идентификатору, расширению, полному имени, mime-типу и пути файла; при перезагрузке обновляет язык на месте, поэтому указатели редакторов остаются действительными. Если профиль остался от предыдущей версии и в нём нет `highlighting.yaml` темы, стили читаются из эталонной конфигурации `path.configurations` (`Configurations` рядом с приложением или `src/Configurations` в дереве исходников); тип базы и недостающие миграции добавляются автоматически, поэтому выбор языка и автоопределение по файлу работают и без `--system-check-reset`. Документ `HighlightingRulesDocument` (xtype `text-chunks`) даёт добавить, изменить или удалить язык теми же правилами и сохраняет его в базу. Детали — `docs/highlighting/README.md`.
- Производительность редактора и большие тексты: `IHighlightHandler` отдаёт фрагменты через visitor (`HighlightSpanVisitor`) без промежуточных векторов и копий `QTextCharFormat`: `HighlightSpan` хранит указатель на формат темы. Обработчик не зависит от `QTextDocument`, поэтому тот же разбор работает в `Highlighter` (просмотр значений через `QSyntaxHighlighter`), `PagedTextHighlighter` и в списках блоков (сообщение чата подсвечивается вызовом `language->handler->highlightLine`). Строки длиннее `Highlighter::MaxHighlightedBlockLength` (2048) не подсвечиваются: регулярные выражения на минифицированной разметке растут квадратично; `PagedTextHighlighter` просто пропускает такие строки. Кнопка 🎨 в ленте «Правка» (`PagedHighlightButton`) включает и выключает подсветку, язык выбирается в свойствах (`PagedHighlightingCombo`). Для очень больших файлов есть виртуальный редактор `PagedTextEditor` (`BaseWidgets/editor/widgets/paged_text_editor.*`) — `QAbstractScrollArea`, в памяти только индекс начал строк и несколько страниц по 2000 строк, страницы читаются с диска по мере прокрутки, индексация идёт в `QtConcurrent`; поддержаны UTF-8 и однобайтовые кодировки (UTF-16/32 — ошибка). Правки хранятся картой «страница → изменённый буфер» (`PagedDocumentBuffer`): изменённая страница остаётся в памяти отдельным списком строк, остальные по-прежнему читаются из файла, поэтому память растёт с объёмом правок, а не с размером файла, а `modifiedPageCount()` показывает число изменённых страниц. Поддержаны ввод текста, Enter/Tab, Backspace/Delete, вставка из буфера обмена (Ctrl+V, кнопка ленты, пункт контекстного меню), вырезание и копирование; история `PagedEditHistory` склеивает набор текста и посимвольное удаление в один шаг отмены, хранит снимки только затронутых страниц (чистая страница восстанавливается чтением из файла — поэтому отмена удаления тысяч страниц почти ничего не стоит) и ограничена числом записей и объёмом. Выделение рисуется после текста и подсветки полупрозрачным слоем, поэтому фон правила подсветки не скрывает выделенный текст. Объём изменённых страниц ограничен `setMemoryBudget()` (по умолчанию 32 МиБ, `0` — без предела; в свойствах — «Предел буфера»): при превышении страницы выгружаются в `QTemporaryFile` в `QDir::tempPath()` (`setAutoRemove(true)`; удаляется при закрытии/сохранении, после аварийного завершения остаток убирает штатная очистка системного temp) и читаются оттуда, а `bufferedBytes()`/`spilledPageCount()`/`spillFilePath()` показывают состояние. `save()`/`saveAs()` пишут результат через `QSaveFile`: изменённые страницы кодируются и разделяются переводом строки исходного файла, неизменённые копируются байт в байт, BOM сохраняется; после записи файл переиндексируется в фоне, курсор и прокрутка восстанавливаются. Пока есть несохранённые правки, перечитывание файла и форматирование на месте не выполняются (несохранённый документ форматируется через временный файл), а смена кодировки меняет её у модели. Документ `PagedTextDocument` (xtype `text-editor`, переменная `path`, она же подсказка вкладки) открывается командой `documents action=create, target=text-editor, path=<файл>` (или `data=<текст>` без файла); у него лента (файл: новый/открыть/сохранить/перечитать; правка: отмена, повтор, вырезать, копировать, вставить, форматирование, подсветка, доступ к общему буферу; поиск), строка поиска `SearchBar` (счётчик `текущее/всего`, переходы от текущего курсора, ↑/↓), выделение мышью и клавиатурой (включая протягивание по полосе номеров строк: Ctrl добавляет строку к набору курсоров, Shift тянет диапазон от курсора), копирование с сохранением табуляции, подсветка вхождений выделенного токена, построчный фоновый поиск, выбор кодировки в свойствах через `EncodingDialog` и `availableEditorEncodings()`, признак изменённости `modified` и сохранение с обновлением `path`, заголовка и события `document.save.complete`. Глобальные параметры текстовых документов — `documents.text.buffer.limit` (МБ), `documents.text.wordwrap`, `documents.text.font.size`, `documents.text.font.family`, `documents.text.encoding`, `documents.text.tab.spaces`, `documents.text.tab.edit`, `documents.text.tab.save`, `documents.text.navigation` — регистрируются в `SystemOptionsRegistry`, хранятся в глобальном контексте и применяются документом `PagedTextDocument` в `onContextAttached()` до открытия файла; значения по умолчанию: буфер 32 МБ, перенос выключен, размер 0 (системный), семейство пустое, кодировка UTF-8. Многокурсорность: Alt+клик добавляет или убирает курсор (на строке — один), Shift+Alt мышью или стрелками выделяет прямоугольную область от верхнего курсора (строки без символов диапазона пропускаются, а вертикальная линия нулевой ширины ставит курсоры на всех строках, которые до неё дотягиваются), Tab/Shift+Tab сдвигают отступ у выделенных целиком строк (Shift+Tab снимает ведущий `\t` или ровно `documents.text.tab.spaces` пробелов), Alt+Up/Down перемещают строки под курсорами, Ctrl+D дублирует целые строки ниже или выделение справа (копия остаётся выделенной), Ctrl+L удаляет строки без копирования в буфер обмена, Ctrl+C/Ctrl+X без выделения работают со строкой целиком, а вставка распределяет строки буфера по курсорам (один курсор — весь текст, меньше курсоров — первые строки, больше — по кругу); одна правка применяется ко всем курсорам, и одна отмена возвращает текст вместе с набором курсоров. Кодировка документа показывается в свойствах подписью с кнопкой «…»: диалог `EncodingDialog` (`TextEditorEncodingDialog`) даёт список с поиском (Qt5Compat `QTextCodec`: UTF-8/16/32, Windows-1250…1258, KOI8-R/U, IBM866, ISO-8859-*, Shift-JIS, GBK/GB18030, Big5, EUC-KR, System) и кнопки «Переоткрыть в выбранной кодировке» и «Отмена»; переоткрытие при несохранённых изменениях спрашивает подтверждение. Кодировка используется при индексации (`QTextDecoder`) и при записи (`QTextCodec::fromUnicode`); модуль `qt5compat` подключается в `vcpkg.json` с фичами `textcodec`/`codecs`/`big-codecs` без `qml`, чтобы не тянуть `qtdeclarative`. В режиме `data` (fetch-api, SystemRouter, DirectoryExplorer) файл не нужен: текст берётся из переменной контекста `data`, сохранение возвращает его обратно и отправляет `document.save.complete`; исходные байты при этом не сохраняются, поэтому переоткрытие в другой кодировке переинтерпретирует текст. Блок «Информация о документе» (`info`) показывает строки, страницы, длину самой длинной строки, объём буфера и состояние доступа к общему буферу. Форматирование: кнопка ленты блокируется на время (`formattingStarted`/`formattingFinished`), несохранённый документ форматируется через временный файл, результат применяется с сохранением позиции курсора и прокрутки, повторное нажатие не запускает второй процесс, а `ExternalCliFormatterPlugin` отключает сигналы процесса перед `kill()` (поздний `finished` не обращается к удалённому указателю). Парсеры prettier 3 — `markdown` и `babel` (имена `md`/`js` в prettier 3 отсутствуют).
- Кнопки интерфейса: в ленте документа (`DocumentRibbon`) кнопка всегда рисуется глифом, а текст действия (и горячая клавиша) уходят в tooltip. Для остальных кнопок предпочтительна пара «глиф + краткая подпись», а уточнения — в tooltip. Размеры, отступы и минимальную ширину кнопок задают стили темы (`assets/themes/*/stylesheets`), а не код. Лента обязана сжиматься вместе с окном: не поместившиеся кнопки скрываются, в правом краю появляется кнопка `⋯` с меню скрытых действий.
- Окна Launcher (`LoginWindow`, `UserWindow`, `WarmupWindow`/`WarmupWidget`, `CodeEditorWindow`, `FetchApiWindow`, `FetchApiQueriesTreeWindow`) — legacy: исходники лежат в `src/Legacy/Launcher/windows/*` и в текущую сборку не входят. Актуальный `src/Launcher` содержит `main.cpp`, `app_controller.*`, `services.*`, `widgets_builder.*`.

**Библиотеки**

- `Libs/Base`: `container_view.h` (`make_deref_view`), `exception.h`, `format.h`, `from.h`, `scoped_timer.h`, `crypto/security_buffer.h`, `crypto/bip_39.h`.
- `Libs/BaseWidgets`: `MdiArea`, `PropertiesListWidget` (`setProperties`/`addProperty`/`removeProperty`/`propertyIds`), `PropertiesGroupWidget` (`properties/properties_group_widget.*`: сворачиваемый раздел панели свойств с ленивым содержимым), `PropertyDescriptorDialog` (`properties/property_descriptor_dialog.*`: общий диалог имени и набора mime-типов свойства — флажки, произвольный mime-тип), `TabColorEditor` (`properties/tab_color_editor.*`: образец цвета, диалог выбора и сброс, сигнал `colorChanged`), `DocumentRibbon`/`RibbonButton` (`ribbon/`: лента документа и кнопка с значком свойств), `PropertyMime` (`properties/property_mime.h`: mime-типы свойств и выбор редактора), `KeyValueEditorWidget`, `FlowLayout`, `ClickableLabel`, lazy tree (`LazyTreeModel`, `LazyTreeView`, `LazyTreeWidget`, `LazyTreeBuilder`), общие узлы дерева (`TreeDataNode`, `ITreeNode`, `TreeNodeRole`, `TreeNodeState`, `TreeNodeGlyph`), пошаговое дерево `DrillDownTree`/`DrillDownTreeModel` (`tree_view/drill_down/`); поставщик БД — `LazyNodesDataProviderDb` в `Content/DatabaseModule/data_providers`.
- `Libs/Graphics`: `BaseOpenGLWidget`, `Camera`, `ShaderProgram`, `UniformBuffer` + `FrameUniformBuffer`/`ViewMatricesUniformBuffer`, `TextureAtlas`, `UploadedTexture`, `TileRenderer`, `Chunk` + `ChunkDrawTileset`/`ChunkDrawBorder`/`ChunkDrawData`, `TextureRegion`, `TileData`, `PixmapExtensions`.
- `Libs/DataStream`: `DataStream`, `DataWriteStream`, `DataStreamBuffer`/`DataStreamFile`/`DataStreamContainer`, `DatFile`, `RawDirectory`, `FileReader`; `paged_text`: `PagedDocumentBuffer`, `PagedEditHistory`, `PagedFileIndexer`, `PagedLineChunks`, `PagedSearch`, `TextLayout`, `PagedTextCursor`.
- `Libs/DataFormat`: `data_format/{bio,frm,gam,gcd,int,json,map,msg,pal,pixmap,pro,sve,txt}/data_reader` и `proto/*` — модели и константы форматов Fallout 2.
- `src/externals/FastNoiseLite` — header-only генератор шума, не из vcpkg.

**Вывод в консоль**

- `ConsoleTable`, `ConsoleJson`, `ConsoleImage` (`Libs/Engine/console/*`); mime-константы `kCommandPrintStyle_Plane`/`kCommandPrintStyle_Table`/`kCommandPrintStyle_Json` (`command_controller.h`); классы стилей `info`, `error`, `success`, `warning`, `system`.

**Цели сборки и тесты**

- Цели: `Launcher`, `RedComplexBase`, `RedComplexBaseWidgets`, `RedComplexResources`, `RedComplexGraphics`, `RedComplexEngine`, `RedComplexDocumentsUI`, `RedComplexDataStream`, `RedComplexDataFormat`, `RedComplexConsoleModule`, `RedComplexDatabaseModule`, `RedComplexDirectoryExplorerModule`, `RedComplexUsersModule`, `RedComplexFetchApiModule`, `RedComplexMessagerModule`, `RedComplexSystemRouterModule`, `RedComplexTextEditorModule`.
- Тесты: `TestEngine` (парсер, контексты, палитра, переменные, буферы контекста и права писателя — `tests/engine`), `TestBufferCommands` (команды `buffer`/`buffer-cursor`/`buffer-edit`/`buffer-read`, общий буфер по ссылке и копия, подключение `PagedTextEditor`/`PagedTextDocument` к буферу `data`, один писатель/много читателей, открытие/сохранение буфера — `src/Content/TextEditorModule/tests`), `TestContextCommands` (команды `variables`/`variable`/`buffers`, типы значений и наследование — `src/Content/ConsoleModule/tests`), `TestUiZones` (зоны `MainWindow`, команды `documents`/`info-panels`/`side-panels`, контексты документов и копирование `application/x-mp-shared` — `tests/ui`), `TestClassManager` (загрузка `main.yaml`, `content.documents`/`delete`, эталонное описание `applications/singletone` — `tests/ui`), `TestHighlighters` (загрузка правил подсветки из темы — `tests/ui`), `TestPagedTextEditor` (виртуальный редактор, поиск, режим `data` и сохранение — `tests/ui`), `TestLazyTreeView` и `TestLazyTreeWidget` (`tests/basewidgets`, ленивое дерево и его панель), `TestLazyNodesDataProviderDb` (CRUD/поиск/свойства в SQLite), `TestSystemRouter` (сервис, документ, mime-типы, кнопка редактора и выполнение скрипта с подстановкой параметров), `TestSystemRouterDb` (схема из миграции: ровно три таблицы, свойства узлов в таблицах, скрипт восстановления контекста, вывода узлов), `TestDatabasesService`, `TestDatabaseBackup` (копии и восстановление файлов баз из `.store`, шифрование, страховочные копии, виджет и документ), `TestItemsService` и `TestInventoriesService` (заготовки), агрегат `run_tests`; отдельной цели `RunTests` в `tests/CMakeLists.txt` нет.

## Ссылки на существующие скилы

## Рабочий процесс разработки

1. **Создание ветки функции**: `git checkout -b feature/your-feature`
2. **Внесение изменений** в соответствии со стандартами кода выше
3. **Сборка и тестирование** — Использовать Qt Test Framework для автоматизированного тестирования
4. **Коммит с понятными сообщениями**: `git commit -m "Description of changes"`
5. **Пуш и создание PR** когда готово

---
