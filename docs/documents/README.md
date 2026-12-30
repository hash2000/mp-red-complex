# Документы

Документ — это любой виджет, созданный через `MainWindow::createWidget()` в
зоне `Document`, `BottomPanel` или `SidePanel`. Даже если фабрика вернула
обычный `QWidget`, `MainWindow` обернёт его в `DocumentWidgetStub`, поэтому у
такого виджета всё равно будет контекст документа.

Основные классы:

- `MainWindow` — `src/Libs/DocumentsUI/ui/main_window.h`;
- `DocumentWidget` — `src/Libs/DocumentsUI/ui/doc_widget.h`;
- `WidgetRegistry` — `src/Libs/DocumentsUI/scripting/widgets/widget_registry.h`;
- `WidgetZoneCommand` — `src/Libs/DocumentsUI/commands/widget_zone_command.cpp`.

## 1. Создание из консоли

Документы и панели создаются командами зон:

```text
documents action=create, target=system-router, id=router
info-panels action=create, target=console, id=console
```

Параметры:

| Параметр | Значение |
|---|---|
| `action` | `create`, `show`, `close`, `list` |
| `target` | xtype или полное имя класса из `WidgetRegistry` |
| `id` | идентификатор документа; без него генерируется UUID |
| `name`, `title`, `glyph`, `tooltip` | параметры создаваемого виджета |
| остальные параметры | становятся начальными переменными контекста документа |

Особенности:

- повторный `id` в той же зоне активирует существующий виджет;
- `id`, занятый виджетом в другой зоне, отклоняется;
- для типа-синглтона `id` всегда равен его `xtype`;
- параметры создаваемого виджета записываются в контекст **до** вызова
  `onContextAttached()`, поэтому документ может прочитать их при инициализации;
- переменные с mime-типом `application/x-mp-shared`, видимые в контексте
  команды, копируются в контекст-создатель документа.

## 2. Создание из C++

```cpp
auto* window = controller->mainWindow();
if (!window) {
    return;
}

const QVariantMap variables = {
    { "path", "C:/data/notes.txt" },
    { "nodeId", 42 }
};

auto* document = window->createWidget(
    "notes",                                  // id
    MainWindow::WidgetKind::Document,         // зона
    "Заметки",                                // title
    "📝",                                     // glyph
    [] { return new MyDocumentWidget(); },    // фабрика
    "Редактор заметок",                       // tooltip
    "my-document",                            // xtype/class
    context,                                  // creatorContext
    variables);                               // начальные переменные
```

`creatorContext` определяет положение контекста документа:

- документ из консоли или загрузчика описания приложения получает
  `.documents.{id}` (создатель — `.documents`);
- документ, созданный другим документом, получает
  `.documents.{creator}.documents.{id}`.

`WidgetZoneCommand` выбирает создателя так: ближайший документ-контекст
команды (`owningDocumentContext()`), иначе глобальный контекст. Поэтому выбор
контекста в консоли не меняет место нового документа.

Фабрика возвращает `QWidget*`. `WidgetRegistry::build()` оборачивает результат
в `DocumentWidget`, если это ещё не документ-обёртка. Владельцем созданного
виджета становится `MainWindow`.

Диалог создания документа (`NewDocumentDialog`, Ctrl+N) задаёт параметры
нового документа: имя (`id`), значок (по умолчанию — из темы), заголовок
и **цвет вкладки**. Тип документа выбирается в списке слева; строка списка
начинается с глифа типа из темы, затем идут `(xtype)` и класс документа:
щелчок
показывает его параметры, **двойной щелчок** сразу подтверждает выбор (как
кнопка «ОК»), а Enter срабатывает по кнопке по умолчанию. Цвет передаётся
в `variables()` переменной `color` (`QVariant<QColor>`); пустое значение
переменную не создаёт, и документ получает цвет из темы.

```cpp
NewDocumentDialog dialog(registry, context);
if (dialog.exec() == QDialog::Accepted) {
    const auto variables = dialog.variables();   // включает color, если выбран
    const auto mimeTypes = dialog.variableMimeTypes(); // наборы типов переменных
    const auto color = dialog.documentColor();   // QColor(), если не выбран
}
```

## 3. `DocumentWidget`

Базовый класс хранит состояние в переменных контекста:

| Переменная | Назначение |
|---|---|
| `location` | адрес или путь, в котором работает документ; подсказка вкладки |
| `title` | краткое наименование документа (чаще всего из `location`) без служебных префиксов |
| `modified` | признак несохранённых изменений; при `true` во вкладке перед названием рисуется `*` |
| `glyph` | явный UTF-8-значок вкладки; пустой — берётся из темы |
| `color` | явный цвет вкладки (`QColor`); невалидный — берётся из темы |
| `xtype` | тип документа, которым он создан (используется группировкой) |
| `class.name` | полное имя класса документа (по нему тема задаёт оформление вкладки) |
| переменные документа | например, `path`, `nodeId`, `selectedNodeId` |

Имена переменных пишутся через точку, с маленькой буквы (`wal.checkInterval`,
`location.left`, `panel.active`). Эта группа обязательна для любого документа:
`DocumentWidget` создаёт недостающие значения при привязке контекста, а
конкретный документ заполняет их по смыслу (см. раздел «Алиасы имён»).

### Алиасы имён

Значение переменной хранится один раз, а имена — ключи этой записи
(`QVariant` + mime-типы). `CommandContext::setVariableAlias(alias, target)`
добавляет записи второе имя: оригинал и алиас после этого равноправны, и
сказать, кто из них главный, нельзя.

- чтение и запись по любому имени меняют одно значение; `variableChanged`
  приходит по **каждому** имени записи, поэтому документ, работающий с
  `path`, узнаёт и об изменении через `location`;
- `variables()`/`variableNames()`/`ownVariables()` перечисляют все имена, так
  что алиас не пропадает из списка переменных;
- mime-типы тоже общие: `setVariableMimeTypes("path", …)` видно и у
  `location`;
- `removeVariable(alias)` убирает только это имя: значение остаётся у других
  имён записи;
- если цели ещё нет, запись создаётся пустой — документ может объявить второе
  имя при привязке контекста, а значение появится позже.

```cpp
context->setVariableAlias("location", "path");   // text-editor: path + location
context->setVariableAlias("path", "location");   // explorer: location + path
context->setVariable("path", "/tmp/a.txt");
QCOMPARE(context->variable("location").toString(), QString("/tmp/a.txt"));
QCOMPARE(context->variableNames(),
         QStringList({ "location", "path" }));    // оба имени в списке
```

То же для буферов: `setBufferAlias`/`removeBufferAlias` — второе имя того же
`std::shared_ptr<ContextBuffer>`; замена буфера под любым именем видна под
всеми. В отличие от переменных, алиас объявляется только для существующего
буфера.

Чтобы документ находился по обоим именам и в диалоге создания (поиск по
переменной документа), оба имени перечисляются в `IDocumentMetadata::variables()`
типа — например, `PagedTextDocumentMetadata` объявляет `path` и `location`.

Методы:

```cpp
QString title() const;
void setTitle(const QString& title);
QString tabTitle() const;         // текст вкладки: "*"+title при modified=true, иначе title

QString glyph() const;              // действующий значок: явный → тема → «📄»
void setGlyph(const QString& glyph); // пустой сбрасывает к значку темы
QString themeGlyph() const;          // значок из темы для класса/xtype
void setThemeGlyph(const QString& glyph);
static const QString& defaultGlyph();

bool isModified() const;
void setModified(bool modified);

QColor color() const;               // цвет вкладки
void setColor(const QColor& color); // невалидный цвет сбрасывает в цвет темы

QString xtype() const;
void setXtype(const QString& xtype);

QString className() const;
void setClassName(const QString& className);

std::shared_ptr<CommandContext> context() const;
void setContext(const std::shared_ptr<CommandContext>& context);

QVariant variable(const QString& name, const QVariant& defaultValue = {});
bool setVariable(const QString& name, const QVariant& value);
bool hasVariable(const QString& name) const;

virtual QWidget* createPropertiesEditor(QWidget* parent);
virtual QList<DocumentPropertyGroup> createPropertyGroups(QWidget* parent);
virtual QWidget* createTabPropertiesEditor(QWidget* parent);
bool showProperties(const QString& groupId = {});
virtual void refresh();
virtual bool save();
virtual bool maybeClose();
```

Жизненный цикл:

1. `MainWindow::createWidget()` создаёт документ и контекст.
2. Начальные переменные записываются в контекст.
3. Документу назначается контекст; вызывается `onContextAttached()`.
4. Изменения переменных приходят в `onContextVariableChanged()`.
5. `refresh()` вызывается кнопкой обновления в панели свойств.
6. `save()` вызывается при закрытии изменённого документа; `maybeClose()`
   решает, можно ли закрыть документ.
7. Изменения шапки документа порождают `titleChanged`, `glyphChanged`,
   `modifiedChanged`; изменение внутренних свойств — `propertiesChanged()`.

### `onContextAttached()`

```cpp
void MyDocument::onContextAttached() {
    const auto path = variable("path", QString()).toString();
    if (!path.isEmpty()) {
        loadFile(path);
    }
}
```

Если переменной нет, `variable()` у `DocumentWidget` создаст её со значением
по умолчанию. Не вызывайте `setContext()` вручную для документов, созданных
через `MainWindow`: это делает окно.

### `onContextVariableChanged()`

```cpp
void MyDocument::onContextVariableChanged(const QString& name, const QVariant& value) {
    if (name == "path") {
        loadFile(value.toString());
    }
}
```

Не забывайте про защиту от рекурсии, если сами пишете ту же переменную из
обработчика.

## 4. Зоны и идентификаторы

`MainWindow::WidgetKind`:

- `Document` — вкладки в центральной области;
- `BottomPanel` — нижняя панель;
- `SidePanel` — боковая панель.

Полезные методы:

```cpp
QWidget* widget(const QString& id) const;
DocumentWidget* document(const QString& id) const;
std::shared_ptr<CommandContext> documentContext(const QString& id) const;
QString activeDocumentId() const;
QStringList widgetIds() const;
QStringList widgetIds(WidgetKind kind) const;
bool showWidget(const QString& id);
bool closeWidget(const QString& id);
```

ID документа должен быть стабильным: по нему ищется существующий виджет и
формируется контекст. Для обычных документов можно передать пустой `id` —
`WidgetZoneCommand` сгенерирует UUID.

### Синглтоны

Если тип зарегистрирован с `singletone = true`, `WidgetRegistry::documentId()`
возвращает `xtype` независимо от запрошенного id. Повторное создание
активирует уже открытый экземпляр. Так обычно работают панели свойств и другие
единственные в приложении документы.

## 5. Регистрация типа

В `src/Executable/RedComplexLauncher/widgets_builder.cpp`:

```cpp
registry->registerFactory(
    WidgetTypeHandler("Content.My.Module.MyDocument",
                      "my-document",
                      false,
                      "Мой документ"),
    [](const QString&, const WidgetBuildHandler& handler) {
        return new MyDocument(handler.parent);
    });
```

`WidgetTypeHandler` содержит:

- `className` — полное имя класса;
- `xtype` — псевдоним для команд и описаний;
- `singletone` — один документ на приложение;
- `title` — подпись по умолчанию;
- `rule` — роль документа (`DocumentRule`), см. раздел 11.

Оформление вкладки по умолчанию (стандартный глиф и цвет) в регистрации
**не задаётся** — его описывает тема в `assets/themes/{theme}/documents.yaml`
по классу документа или `xtype` (см. раздел 10). Явные глиф и цвет документа
задаются при создании (`glyph=` в команде, `glyph:` в yaml, панель свойств).

`WidgetBuildHandler` дополнительно содержит `name`, `parent`, `options`,
`context`.

## 6. Метаданные документа

`IDocumentMetadata` (`src/Libs/DocumentsUI/scripting/widgets/i_document_metadata.h`)
описывает обязательные переменные типа. Метаданные регистрируются по полному
имени класса:

```cpp
registry->registerDocumentMetadata(
    "Content.My.Module.MyDocument",
    std::make_unique<MyDocumentMetadata>());
```

`MyDocumentMetadata::variables()` возвращает список `DocumentVariable`:
имя переменной и набор mime-типов (`mimeTypes`). Диалог создания документа
использует основной тип, чтобы показать поле и выбрать редактор значения;
все выбранные типы записываются в контекст создаваемого документа.

## 7. Обмен состоянием

Документы не должны напрямую вызывать методы друг друга. Используйте контекст:

```cpp
// В документе A
setVariable("selectedId", id);

// В документе B
connect(context().get(), &CommandContext::variableChanged, this,
    [this](const QString&, const QString& name, const QVariant&, const QVariant& value) {
        if (name == "selectedId") {
            showDetails(value);
        }
    });
```

Если нужно уведомить о завершении операции:

```cpp
context()->fireEvent(CommandContext::documentSaveCompleteEvent());
```

Для пакетного обновления используйте `beginVariablesBatch()` /
`endVariablesBatch()` — подписчики получат одно событие
`variables.batch.complete`.

## 8. Панель свойств и лента документа

Принцип: **функции — в ленте документа, параметры — в панели «Свойства»**.
Любой параметр (в том числе параметры функциональной кнопки) редактируется в
панели свойств; в ленте остаются только действия.

Панель показывает параметры активного документа сгруппированными разделами
(`PropertiesGroupWidget`,
`src/Libs/BaseWidgets/properties/properties_group_widget.*`):

| Группа (`id`) | Содержимое |
|---|---|
| `document` — «Свойства документа» | `createPropertiesEditor()` и вложенные группы `createPropertyGroups()` (например, `search` — «Параметры поиска») |
| `tab` — «Свойства вкладки» | `createTabPropertiesEditor()`: заголовок, значок, цвет (`TabColorEditor`), тип, признак изменений |
| `context` — «Параметры контекста» | имя контекста (только для чтения, кнопка копирования) и вложенная группа `context.variables` |
| `context.variables` — «Переменные контекста» | список видимых переменных; **строится лениво** — при первом раскрытии |

API панели: `setDocument`, `revealGroup(id)`, `isGroupExpanded(id)`,
`groupIds()`, сигнал `groupExpanded(id)`. Состояние раскрытия групп
сохраняется между перестройками панели.

### Документ и группы свойств

```cpp
QWidget* createPropertiesEditor(QWidget* parent);                    // «Свойства документа»
QList<DocumentPropertyGroup> createPropertyGroups(QWidget* parent);  // вложенные группы
QWidget* createTabPropertiesEditor(QWidget* parent);                 // «Свойства вкладки»
```

`DocumentPropertyGroup` содержит `id`, `title`, `editor` и `expanded`:

```cpp
QList<DocumentPropertyGroup> MyDocument::createPropertyGroups(QWidget* parent) {
    DocumentPropertyGroup group;
    group.id = "filters";
    group.title = tr("Фильтры");
    group.editor = buildFiltersEditor(parent);
    return { group };
}
```

`createPropertiesEditor()` по умолчанию возвращает пустой `QFormLayout`;
наследник добавляет строки. Если у документа нет своих параметров и
дополнительных групп, группа «Свойства документа» не создаётся.

### Значок свойств у кнопки ленты

`DocumentRibbon` и `RibbonButton` (`src/Libs/BaseWidgets/ribbon/`) — общая
лента документа. Кнопка с параметрами создаётся с идентификатором группы:

```cpp
auto* group = ribbon->addGroup(tr("Поиск"));
auto* search = ribbon->addButton(group, "🔍", tr("Поиск"), "search");
connect(search, &RibbonButton::clicked, this, ...);           // действие
connect(ribbon, &DocumentRibbon::propertiesRequested, this,  // значок ⚙
        [this](const QString& id) { showProperties(id); });
```

Большая часть кнопки выполняет действие, маленький круглый значок в правом
нижнем углу раскрывает группу свойств действия: `DocumentWidget::showProperties(id)`
находит окно-оболочку и вызывает `MainWindow::showDocumentProperties(doc, id)`,
которая показывает панель «Свойства», раскрывает группу и её предков.

Если документ меняет набор свойств, вызовите `emit propertiesChanged()`.

Списки свойств внутри групп (`PropertiesListWidget`) работают без собственного
вертикального скролла (`setScrollable(false)`): они растягиваются по высоте,
а прокручивается вся панель свойств. Собственный скролл остаётся у списков,
которые используются вне панели (диалог создания документа и т. п.).

### Текстовый редактор

В ленте `PagedTextDocument` (xtype `text-editor`) остаются функции «Файл»,
«Правка» и «Поиск». Параметры поиска — регистр и подсказка — редактируются в
панели свойств; язык подсветки и размер шрифта — параметры документа в группе
«Свойства документа». Отдельного документа-редактора кода больше нет:
`text-editor` — единственный редактор текста; убранный редактор кода
(`CodeEditorWidget`/`CodeEditorDocument`) лежит в `src/Legacy` и в сборку не
входит.

### Переменные контекста

В группе «Переменные контекста» показаны все видимые переменные контекста
(собственные и унаследованные), их значения только для чтения и подсказка:
собственная или унаследованная переменная и mime-тип значения. Список
обновляется по сигналу `CommandContext::variableChanged`, но создаётся только
после раскрытия группы. У документа без контекста группа не создаётся.

### Сохранение состояния в узел SystemRouter

В заголовке панели свойств, левее кнопки «Обновить», одна компактная кнопка:

| Кнопка | Тултип | Действие |
|---|---|---|
| 💾 `PropertiesSaveNodeButton` | «Сохранить узел в системный маршрутизатор…» | диалог сохранения состояния документа в узел |

Кнопка доступна, только когда у документа есть контекст. Восстановление
переменных контекста из узла в буфере обмена осталось программным API
(`pasteNodeFromClipboard()`), отдельной кнопки в панели нет.

Кнопка сохранения выполняет команду `system-router-save-node` с параметром
`context` — namespace контекста документа
(`PropertiesPanel::saveNodeToRouter()`). Команда открывает
`SystemRouterSaveNodeDialog`:

- слева — выбор базы (`SystemRouterService::availableDatabases`/`setDatabase`)
  и дерево узлов на всю высоту с полным управлением (`SystemRouterTreeWidget`:
  добавление, удаление, переименование, поиск, перемещение, контекстное меню);
- справа сверху — глиф узла: его можно указать новому узлу прямо в диалоге,
  не открывая свойства узла; поле подсказывает значок документа;
- ниже — параметры для сохранения: переменные контекста документа. По
  умолчанию отмечены только параметры восстановления, которые объявили
  метаданные типа документа (`IDocumentMetadata::restoreVariables()`), —
  например, у fetch-api это параметры запроса, а не результат ответа;
  остальные переменные (собственные и унаследованные) можно отметить вручную;
- ещё ниже — текущие параметры выбранного узла (`SystemRouterNodeViewWidget`),
  чтобы видеть, что будет заменено.

Сохранение заменяет параметры выбранного узла отмеченными переменными и
добавляет параметр-команду:

```json
{
  "command": {
    "value": "documents action=create, target=Content.SystemRouter.SystemRouterTree",
    "mime-types": [ "application/x-mp-command" ]
  },
  "path": {
    "value": "C:/data/notes.txt",
    "mime-types": [ "text/x-file-path", "application/x-mp-context-variable" ]
  }
}
```

- `target` — класс документа из переменной `class.name` (запасной вариант —
  `xtype`), поэтому виджет создаётся того же типа, что и сохраняемый;
- **только параметры восстановления** из `restoreVariables()` получают
  mime-тип `application/x-mp-context-variable`: по нему
  `SystemRouterScript` передаёт параметр в контекст выполнения. Остальные
  отмеченные вручную переменные сохраняются обычными параметрами — значение
  останется в узле, но при запуске в документ не попадёт (признак можно
  добавить вручную в редактировании узла). Структуры дополнительно получают
  `application/json`, чтобы значение сохранилось и восстановилось как данные;
- `title` сохраняется как обычная переменная-параметр: команда
  `documents action=create` читает её как одноимённый параметр (заголовок
  вкладки);
- `glyph` в списке переменных не показывается — его задаёт поле «Глиф узла».
  Значение записывается свойством `glyph` с mime-типами `text/plain` и
  `application/x-mp-context-variable`: узел получает значок в дереве, а
  документ — тот же значок при восстановлении. Пустое поле убирает свойство.

Какие переменные нужны для восстановления, решает метаданные типа документа
(`IDocumentMetadata`, реализации — `FetchApiDocumentMetadata`,
`PagedTextDocumentMetadata`, `DatabaseBackupDocumentMetadata`,
`SingleExplorerDocumentMetadata`, `DualExplorerDocumentMetadata`). Например,
у fetch-api это `title`, `method`, `headers`, `params`, `body` и остальные
параметры запроса и его тела, тайм-ауты, `ssl-policy`, `verbose` и `handler`;
вычисляемый `location` и результат ответа (`data`, `response-headers`,
`status-code`, …) по умолчанию не отмечаются.
У текстового редактора — `path` и `data`, у резервного копирования — `store`.

Запуск узла (контекстное меню «Запустить…» в дереве) выполняет
параметр-команду: `SystemRouterScript::applyNodeProperties()` кладёт помеченные
параметры в контекст выполнения, а `WidgetZoneCommand::executeCreate()`
передаёт их создаваемому документу как начальные переменные — виджет
открывается с сохранёнными параметрами. Идентификатор узла в команду не
записывается: обычный документ получает новый id, а тип-синглтон активируется
по своему `xtype`.

Программный API панели: `saveNodeToRouter()`, `pasteNodeFromClipboard()`,
`nodeClipboardJson()`/`copyNodeToClipboard()` (JSON-формат
`LazyTreeNodeClipboard` остаётся для обмена через буфер обмена), сигнал
`errorOccurred(message)`. Кнопки восстановления узла в заголовке нет:
`pasteNodeFromClipboard()` вызывается только из кода.

Вставка JSON обновляет значения переменных контекста документа: свойства из
буфера применяются к контексту (`setVariable` + mime-типы), параметры узла
(`restore-context` и `destination-context-name`) пропускаются, служебные
mime-типы снимаются. Сам узел вставляется в дерево маршрутизатора — см.
[Узлы SystemRouter](../system-router/nodes.md#13-копирование-и-вставка-узлов).

### Двунаправленная связь документа и контекста

Чтобы состояние документа всегда было актуальным (и копировалось без потерь),
`DocumentWidget` связывает поля документа и переменные контекста в обе
стороны:

- `documentVariables()` — имена переменных из метаданных типа документа;
- **контекст → UI**: при изменении переменной вызывается
  `applyDocumentVariable(name, value)`; наследник обновляет своё поле
  (например, fetch-api заполняет адрес, тело, параметры, заголовки);
- **UI → контекст**: наследник вызывает `setDocumentVariable(name, value)`
  при правке поля; на время записи обратная реакция не вызывается, поэтому
  петли нет;
- `flushDocumentVariables()` — зафиксировать состояние интерфейса перед
  копированием (панель свойств вызывает его перед сборкой JSON).

Документы с метаданными реализуют `applyDocumentVariable()` и пишут
переменные при правке: fetch-api (`requestEdited` → `writeRequestToContext`),
текстовый редактор (`path` + алиас `location`), резервное копирование БД
(`store`).

## 9. Текстовый редактор: `path`, `location` и `data`

`PagedTextDocument` (xtype `text-editor`) поддерживает два режима:

- обычный файл: путь в `path`, сохранение пишет в файл;
- данные: содержимое в `data`, редактор не требует файла.

Стандартные переменные: `path` — путь файла, он же алиас `location` (документ
находится по обоим именам), `title` — имя файла из `path`, `location` — тот
же путь и подсказка вкладки (`variableAlias("location") == "path"`). Имя
файла обновляется при открытии и переименовании; заголовок, заданный в
команде (`title=`), перекрывает имя файла и не подменяется.

Правила режима `data`:

1. Если есть `path` и файл существует — источник истины файл; `data` не
   изменяется.
2. Если `path` задан, но файла нет — редактор открывает `data`, а при
   сохранении обновляет и `data`, и файл.
3. Если `path` нет — сохранение обновляет только `data`, диалог выбора файла
   не показывается.
4. После успешного сохранения отправляется `document.save.complete`.

Используйте этот режим для скриптов SystemRouter: свойство-команда открывается
в `text-editor`, а сохранение записывает текст обратно в значение свойства.
Заголовок, заданный в команде (`title=`), редактор не подменяет.

## 10. Вкладки: цвет, порядок и группировка

Панель открытых документов (`DocumentTabsPanel`,
`src/Libs/DocumentsUI/ui/doc_tab_panel.*`) показывает вкладки так, как решило
**правило сортировки/группировки**. Правила лежат в
`src/Libs/DocumentsUI/ui/doc_tab_panel/document_tabs_order.*`:

| Правило (`id`) | Что делает | Ручная сортировка |
|---|---|---|
| `manual` | порядок задаёт пользователь | да |
| `color` | группы по цвету вкладки (`color`), «Без цвета» — последняя | нет |
| `xtype` | группы по типу документа (`xtype`), «Без типа» — последняя | нет |

Активное правило хранится в системном параметре `documents.tabs.order`
(переменная глобального контекста) и меняется в документе системных настроек
(кнопка ⚙ на панели кнопок справа). Одновременно действует одно правило.

Оформление вкладки (цвет и стандартный глиф) задаётся двумя способами, они
складываются по приоритету:

1. **свои значения документа** — переменные `color` и `glyph`; цвет и глиф
   редактируются в панели свойств («Цвет вкладки», «Значок»). Пустое значение
   означает «взять из темы»;
2. **значения из темы** — привязка к классу документа или его `xtype` в файле
   `assets/themes/{theme}/documents.yaml`.

```yaml
# assets/themes/{theme}/documents.yaml
tabs:
  default: "#3c3c3c"            # необязательный цвет для всех вкладок
  defaultGlyph: "📄"             # необязательный глиф для всех вкладок
  colors:
    Content.TextEditor.PagedText: "#61afef"   # полное имя класса
    text-editor: "#61afef"                    # xtype
  glyphs:
    Content.TextEditor.PagedText: "📝"
    text-editor: "📝"
```

Ключ — полное имя класса (`WidgetTypeHandler::className`) или `xtype`; класс
важнее `xtype`, `default`/`defaultGlyph` используются, если привязки нет.
Стандартные глифы раньше задавались при регистрации типа в `WidgetsBuilder`
(`WidgetRegistry::registerFactory`) — теперь они живут в теме.

Панель вкладок читает файл из каталога темы (`path.theme` в ресурсах) при
создании: цвета применяются к уже открытым документам и участвуют
в группировке по цвету, а глиф передаётся документу как запасной
(`DocumentWidget::setThemeGlyph`). Если глифа нет ни у документа, ни в теме,
действует `DocumentWidget::defaultGlyph()` (`📄`). Панель рисует цветную
полосу слева от значка.

```cpp
// Оформление можно задать и программно (например, в тестах):
panel->setDocumentTabTheme(DocumentTabTheme::loadFromThemeDirectory(themeDir));
```

Перетаскивание вкладок мышью работает при правиле `manual`: нажатие на
вкладку и движение вверх/вниз показывает линию вставки, отпускание меняет
порядок. При группировке перетаскивание отключено — порядок задаёт правило.

Текст вкладки для любого типа документа формируется в одном месте —
`DocumentWidget::tabTitle()`: чистый `title`, а при `modified == true` —
`*` перед названием (например, `*Узел`), без записи маркера в переменную `title`.
Переменная контекста `modified` синхронизируется с признаком документа базовым
классом (`setModified()` или `context->setVariable("modified", …)` дают один
результат). Конкретные документы не дописывают в `title` маркеры изменённости
или режима редактирования. У document-проводника (`dual-explorer`/`single-explorer`) заголовок
сразу берётся из каталога активной панели; явно заданный `title` имеет
приоритет. Контекстное меню вкладки содержит только действия закрытия —
меню копирования переменных (значений и имён) убрано.

Чтобы добавить новый вариант, реализуйте `IDocumentTabsOrderStrategy` и
зарегистрируйте его в конструкторе `DocumentTabsOrderRegistry`; системный
параметр и интерфейс настроек соберут список значений сами
(`registerDocumentTabsOrderOption`).

```cpp
// Программная сортировка (например, из команды или теста)
panel->moveDocument(document, 0);      // на первую позицию
panel->setOrderStrategy("xtype");      // включить группировку по типу
```

## 11. Роль документа: `DocumentRule`

`WidgetTypeHandler::rule` описывает роль документа. Это не отдельный вид
виджета: документ сохраняет все обычные функции, но получает дополнительные
привилегии и ограничения. Правила роли применяет **interceptor контекста**
(`IContextInterceptor`, `src/Libs/Engine/scripting/command_context/*`): он
решает, в каком контексте создаётся документ, какой у контекста
`VariablesMode`, разрешены ли события и изменение переменных. Проверки правил
приоритетнее режима переменных.

| Роль | Контекст | `VariablesMode` | Назначение |
|---|---|---|---|
| `DocumentRule::Document` | `.documents.{id}` | `Lazy` | обычный документ (текущее поведение) |
| `DocumentRule::SystemOptions` | `.options` | `Mutable` | документ системных настроек |

```cpp
registry->registerFactory({ SystemOptionsDocument::className(),
                            SystemOptionsDocument::xtype(),
                            /*singletone*/ true,
                            QStringLiteral("⚙"),
                            QStringLiteral("Системные настройки"),
                            DocumentRule::SystemOptions },
    [](const QString&, const WidgetBuildHandler& handler) {
        return new SystemOptionsDocument(handler.parent);
    });
```

`MainWindow::createWidget()` берёт роль из `WidgetRegistry::typeInfo(type)` и
передаёт её в `CommandContext::createDocumentContext(id, rule)`. Правила
создаются фабрикой `createContextInterceptor(rule)`, поэтому новая роль — это
новый interceptor и одна ветка фабрики.

## 12. Системные настройки

Системные параметры приложения — переменные **глобального контекста**. Их
описания (подпись, тип, допустимые значения, значение по умолчанию) хранит
`SystemOptionsRegistry` (`src/Libs/Engine/scripting/system_options/`).

Правила доступа:

- `.documents` создаётся как `ReadOnly`, поэтому документы не могут менять
  системные параметры: их записи остаются в собственных переменных;
- документ с ролью `DocumentRule::SystemOptions` работает в контексте
  `.options` в режиме `Mutable`: его записи попадают в глобальный контекст;
- значения по умолчанию записывает `CommandController::initSystemContexts()`
  при запуске, поэтому настройки существуют независимо от открытого документа.

Документ настроек — `SystemOptionsDocument`
(`src/Libs/DocumentsUI/ui/main_window/system_options_document.*`), xtype
`system-options`. Он открывается кнопкой ⚙ на панели кнопок справа или
командой:

```text
documents action=create, target=system-options
```

Новый системный параметр добавляется регистрацией описания и (при
необходимости) значения по умолчанию:

```cpp
SystemOption option;
option.name = "documents.tabs.order";
option.title = "Сортировка вкладок документов";
option.type = SystemOptionType::Enum;
option.values = { "manual", "color", "xtype" };
option.valueTitles = { "Ручная сортировка", "Группировка по цвету", "Группировка по типу" };
option.defaultValue = "manual";
controller->systemOptions()->registerOption(option);
```

## 13. Правила

- Не создавайте документы в обход `MainWindow::createWidget()`.
- Не назначайте `DocumentWidget::setContext()` вручную, если документ создан
  окном.
- Не храните путь и состояние в статических переменных — используйте контекст.
- Для ошибок используйте `printError()` / `printWarning()`, а не `QMessageBox`.
- При создании дочернего документа передавайте его контекст в
  `createWidget(..., creatorContext, ...)`, чтобы сохранить цепочку владения.
- Для одноразовых вычислений создавайте дочерний контекст, а не меняйте
  глобальные переменные.
- **Контент документа никогда не растягивает и не перемещает главное окно.**
  Никакое значение (длинный URL, путь, JSON в одну строку, широкий редактор) не
  должно увеличивать минимальный размер окна. Области документов и панелей
  (`DocumentArea`, `SideHostPanel`, `BottomPanel`) задают своим стекам явный
  минимум `1×1`, поэтому минимум страницы не доходит до `QMainWindow`; не
  поместившийся контент обрезается. В самом документе длинные строки лучше
  показывать сокращённо (`QFontMetrics::elidedText`, `ElideMiddle`) с полным
  значением в подсказке, а ширинозависимые поля не должны требовать ширину по
  содержимому (`QSizePolicy::Ignored` по горизонтали).
- **Панель свойств прокручивается только по вертикали.** Длинные пути и
  адреса показываются виджетом `ElidedPathField` (`BaseWidgets/properties`):
  текст сокращается по центру, полное значение — в подсказке, рядом кнопка
  копирования. Горизонтальная прокрутка панели отключена, поля не задают
  минимальную ширину по тексту.

## См. также

- [Контексты](../contexts/README.md)
- [Команды консоли](../console/commands.md)
- [SystemRouter](../system-router/README.md)
- [Резервное копирование БД](../database-backup/README.md)
- [Просмотр баз данных](../database-query/README.md)

## Документы Collab

Типы совместной работы (`Content/CollabModule`): `collab-network` (одиночный
настройки сети, `collab.discovery` и NAT), `collab-services` и `collab-service`
(параметры сервиса, права, участники, секция «Резерв и ведущий»), `collab-lobby`
(комнаты пиров, синглтон/некоторые правила задаются в `WidgetTypeHandler`),
`collab-audit`, `collab-invites` (**синглтон** — таблица выданных приглашений со
статусами без вывода токена в колонках; принимает переменную `collab.service`;
в теме зарегистрирован цвет и глиф класса и `xtype` в `tabs.colors` и `tabs.glyphs`,
теги базы `documents` — `collab` и `collab-settings`) и сервисные экземпляры
`collab-text`, `collab-whiteboard`, `collab-chat` (один сервис = один документ;
`id` = `serviceId`, `title` синхронизируется с именем сервиса). Полный состав и
роли указаны в разделе 11.1 `docs/collab-servers/README.md`.
