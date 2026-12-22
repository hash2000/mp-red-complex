# Соглашения о коде RedComplex

Нормативные требования к C++/Qt-коду, именованию, форматированию, организации файлов и тестов. Они действуют для всего репозитория; корневой [`AGENTS.md`](../../AGENTS.md) содержит краткое ядро этих правил и маршрут к подробностям.

Подробные требования ниже — владелец этой темы. Если практика меняется, обновляйте документ вместе с кодом; примеры не заменяют правила.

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
