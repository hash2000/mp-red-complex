# Interaction

Библиотека «инструмент ↔ вид» для приложений с несколькими видами: 3D-вьюпорт,
2D-вид сверху, UV-редактор, таймлайн, канвас. Библиотека входит в `Libs` как
`RedComplexInteraction` и использует Qt 6 (`Core`, `Gui`) вместо собственных
математических типов, assertion-макросов и наблюдателей.

## Зачем

Наивная схема «`if/else` по активному инструменту внутри каждого вида» не
масштабируется: инструмент ведёт себя по-разному в разных видах, состояния
пересекаются, порядок обработки событий неявен.

`Interaction` даёт:

* одну **упорядоченную цепочку адаптеров** (`ToolChain`) на каждый вид;
* единый реестр состояния инструментов (`ToolBox`);
* явные правила диспетчеризации (fan-out и short-circuit);
* переиспользуемые трекеры drag/жеста и DnD;
* Qt-сигналы для реакции видов на смену состояния инструмента.

## Модель

| Сущность | Ответственность | Не знает |
|---|---|---|
| `Tool` | `active/initiallyActive`, `activate()/deactivate()`, Qt-сигналы | о мыши, GPU, камере, виде |
| `ToolController` | адаптер `Tool` к событиям **одного** вида | о других видах и о том, кто его вызвал |
| `ToolChain` | упорядоченный контейнер контроллеров + диспетчеризация | о платформе ввода |
| `ToolBox` | реестр `Tool`, эксклюзивные группы, подавление, модальный стек, drag/DnD-трекеры, `enabled` | о конкретных видах |
| `ViewConnector` | мост «события платформы → `ToolBox`/`ToolChain`», владеет цепочкой и `InputState` | о бизнес-логике инструментов |
| `GestureTracker` | захват drag/жеста: `update`, `end`, `cancel`, render | о диспетчеризации |
| `DropTracker` | DnD-lifecycle: `move`, `leave`, `drop` | — |
| `InputState` | неизменяемый снимок ввода для одного события | о платформе |

`Tool` и `ToolBox` — `QObject`. Сигналы `Tool`:

* `toolActivated(Interaction::Tool*)`;
* `toolDeactivated(Interaction::Tool*)`;
* `refreshViewsRequested()`;
* `toolHandleSelectionChanged()`.

Подписка выполняется штатным `QObject::connect`, отписка — автоматическая при
разрушении отправителя или получателя:

```cpp
QObject::connect(&tool, &Interaction::Tool::toolActivated, view, &MyView::refresh);
```

## Qt-типы

Библиотека не дублирует то, что уже есть в Qt:

* `QVector3D` — точки и направления (`Ray`, `Hit::hitPoint`);
* `QPointF` — позиция/дельта мыши и scroll;
* `Qt::KeyboardModifiers`, `Qt::MouseButtons`, `Qt::MouseButton` — ввод;
* `QStringView` — payload DnD;
* `Q_OBJECT`, сигналы и `Q_ASSERT`/`Q_ASSERT_X` — вместо собственного
  `Notifier` и `detail/assert.h`.

`Camera` остаётся непрозрачной базой: ядро не навязывает проекцию, вид строит
луч сам и кладёт указатель на камеру в `InputState`.

## Публичный контракт диспетчеризации

### Правило A — fan-out (void-обработчики)

`pick`, `mouseDown`, `mouseUp`, `mouseMove`, `mouseScroll`,
`modifierKeyChange`, `setRenderOptions`, `render` вызываются у **всех
активных** контроллеров в порядке добавления. Возвращаемого значения нет,
обход не прерывается.

### Правило B — short-circuit (значимые обработчики)

`mouseClick`, `mouseDoubleClick`, `acceptMouseDrag`, `acceptGesture`,
`shouldAcceptDrop`/`acceptDrop` (`dragEnter`), `cancel` обходят цепочку и
**останавливаются на первом успехе** (`true`, не-null трекер или `true`).

### Правило C — активность

Перед любым вызовом контроллера цепочка проверяет `controller.tool().active()`.
Неактивный инструмент полностью невидим для вида: ни `pick`, ни `render`, ни
события, ни drag/DnD.

### Правило D — порядок = приоритет

**Порядок `addToolController()` / `ToolChain::append()` — это приоритет.**

* первый добавленный контроллер получает значимые события (`mouseClick`,
  `acceptMouseDrag`, ...) раньше остальных;
* для fan-out методов он также вызывается первым;
* «жадные» инструменты (gizmo, кисть, вставка) добавляются последними;
* камера и навигация — первыми.

Это часть публичного контракта, а не деталь реализации. Менять порядок
добавления — значит менять поведение приложения.

### Правило E — захват drag/жеста

`ToolBox::startMouseDrag()` вызывает `chain.acceptMouseDrag()`. Получив
`GestureTracker`, `ToolBox` монопольно владеет им до
`endMouseDrag()`/`cancelMouseDrag()`. Пока drag активен, `mouseMove` и
`mouseScroll` идут в трекер, а не в цепочку.

`GestureTracker::update()` возвращает `false` — это контрактное завершение:
`ToolBox` сам вызовет `end(inputState)` и освободит трекер.

### Правило F — отмена

`cancel()` выбирает первое сработавшее действие:

1. активный drag → `GestureTracker::cancel()`;
2. `ToolChain::cancel()` (short-circuit по контроллерам);
3. деактивация верхнего модального инструмента.

Модальность задаётся при создании: `Tool{false}` — модальный инструмент, при
активации он попадает в модальный стек; `Tool{true}` — фоновый (камера,
навигация) и в стек не попадает. `toggleTool()` — обычный переключатель
активации, а не отдельный способ сделать инструмент модальным.

### Правило G — пикинг

`ViewConnector::updatePickResult()`:

1. `pickRequest(const QPointF&)` вида даёт луч и камеру;
2. `pick(ray)` вида возвращает базовые хиты сцены;
3. `ToolBox::pick(chain, inputState, result)` даёт каждому активному
   контроллеру добавить свои хиты (хэндлы инструмента);
4. итоговый `PickResult` сохраняется в `InputState` (`pickResult()`).

`PickResult::addHit()` держит список отсортированным по `distance`, затем по
`TypeMask`; `first(filter)` выбирает лучший по `error` внутри фильтра.

`InputState::modifierKeysPressed(Qt::NoModifier)` и
`mouseButtonPressed(Qt::NoButton)` означают «ничего не нажато» — это удобно для
проверки «голого» клика. Для ненулевых масок проверяются все биты.

## Жизненный цикл и владение

* `ToolController` хранит **ссылку** на `Tool` и не владеет им.
* `ToolBox` управляет активацией; `addTool(Tool&)` — «заимствование»,
  `addTool(std::unique_ptr<Tool>)` — передача владения.
* Владелец вида владеет контроллерами (`ViewConnector` владеет своей
  `ToolChain`).
* `ToolBox` должен пережить виды: сначала разрушаются виды (и их контроллеры),
  затем `ToolBox`, затем заимствованные `Tool`. Инструменты, переданные в
  `ToolBox` через `unique_ptr`, уничтожаются вместе с ним.
* Библиотека не потокобезопасна; события должны идти из потока UI.

## Структура

В корне библиотеки лежат только `CMakeLists.txt`, обобщающий `interaction.h` и
каталоги с реализацией. Потребителю достаточно подключить один заголовок.

```text
src/Libs/Interaction/
  CMakeLists.txt
  interaction.h        umbrella-заголовок
  core/                базовые типы события и снимок ввода
    ray.h  hit.h/.cpp  camera.h  render.h
    events.h  input_state.h
  tools/               инструменты, контроллеры, цепочка, реестр
    tool.h/.cpp
    tool_controller.h/.cpp
    tool_chain.h/.cpp
    tool_controller_group.h/.cpp
    tool_box.h/.cpp
    gesture_tracker.h  drop_tracker.h
  views/
    view_connector.h/.cpp
```

Подключение:

```cpp
#include "Libs/Interaction/interaction.h"
```

CMake-цель — `RedComplexInteraction`; она линкует `Qt6::Core` и `Qt6::Gui`,
`AUTOMOC` включён для `Q_OBJECT`.

## Минимальный вид

```cpp
class MyView : public Interaction::ViewConnector {
public:
  MyView(Interaction::ToolBox& box) {
    setToolBox(box);
    addToolController(std::make_unique<CameraController>(_camera));
    addToolController(std::make_unique<SelectionController>(_selection));
    addToolController(std::make_unique<MoveController>(_moveTool)); // ниже приоритетом
  }

private:
  Interaction::PickRequest pickRequest(const QPointF& position) const override {
    return {_camera.ray(position), &_camera};
  }

  Interaction::PickResult pick(const Interaction::Ray& ray) const override {
    auto result = Interaction::PickResult::byDistance();
    _scene.pick(ray, result);
    return result;
  }
};
```

## Свой инструмент и контроллер

```cpp
class GizmoTool : public Interaction::Tool {
public:
  GizmoTool() : Tool{false} {}                 // модальный: выключен по умолчанию
  bool ownsSelection() const override { return true; }
};

class GizmoController3D : public Interaction::ToolController {
public:
  explicit GizmoController3D(GizmoTool& tool) : _tool{tool} {}

  Interaction::Tool& tool() override { return _tool; }
  const Interaction::Tool& tool() const override { return _tool; }

  void pick(const Interaction::InputState& is, Interaction::PickResult& result) override {
    if (auto hit = _tool.handle().pick3D(is.pickRay())) {
      result.addHit(*hit);
    }
  }

  void setRenderOptions(const Interaction::InputState& is, Interaction::RenderContext& rc) const override {
    highlightHandleUnderMouse(is, rc);
  }

  void render(const Interaction::InputState&, Interaction::RenderContext&, Interaction::RenderBatch& batch) override {
    _tool.handle().render(batch);
  }

  std::unique_ptr<Interaction::GestureTracker> acceptMouseDrag(const Interaction::InputState& is) override {
    if (!_tool.handle().hit(is.pickResult())) {
      return nullptr;
    }
    return std::make_unique<GizmoDragTracker>(_tool);
  }

  bool cancel() override { return _tool.cancelOperation(); }

private:
  GizmoTool& _tool;
};
```

## Активация, эксклюзивность, подавление

```cpp
box.addTool(gizmoTool);                                 // регистрация
box.addExclusiveToolGroup(gizmoTool, rotateTool, clipTool);
box.suppressWhileActive(rotateTool, moveTool, extrudeTool);

box.toggleTool(gizmoTool);       // включить/выключить, попадает в модальный стек
box.deactivateCurrentTool();     // погасить верхний модальный
box.deactivateAllTools();        // при загрузке документа
```

`toggleTool` при активном «соседе» по эксклюзивной группе сначала деактивирует
его. `suppressWhileActive` временно гасит перечисленные инструменты и
восстанавливает те из них, которые были активны до подавления.

`ToolControllerGroup` — композитный контроллер для случая, когда несколько
адаптеров должны выглядеть как один инструмент. Внутренняя цепочка сохраняет
свой приоритет; собственный `Tool` группы работает как общий выключатель. Если
`Tool` не передан в конструктор, группа создаёт собственный активный `Tool`.

## Кадр и DnD

```cpp
renderScene(rc, batch);
connector.setRenderOptions(rc);   // только активные инструменты
connector.renderTools(rc, batch); // только активные инструменты
batch.render(rc);

bool accepted = view.dragEnter(QPointF(x, y), QStringLiteral("entity:light"));
view.dragMove(QPointF(x, y));
view.dragDrop(QPointF(x, y));
```

## Backend

Qt-события конвертируются в `Interaction::MouseEvent`/`ScrollEvent`/
`GestureEvent`/`KeyEvent`; сами события уже используют `QPointF` и Qt-флаги,
поэтому конвертер минимален.

```cpp
Interaction::MouseEvent event;
event.type = Interaction::MouseEvent::Type::Press;
event.position = mouseEvent->position();
event.button = mouseEvent->button();
event.modifiers = mouseEvent->modifiers();
connector.processEvent(event);
```

Порядок в backend-адаптере:

* `mouseMove` → `updatePickResult()` → `chain.mouseMove`;
* на `press` — `updatePickResult()` **до** `mouseDown`;
* на drag-start — курсор возвращается в точку клика и пере-пикируется (это уже
  делает `ViewConnector`).

## Тесты

```bash
cmake --build build/x64-Clang-Debug --target TestInteraction
ctest --test-dir build/x64-Clang-Debug -R TestInteraction --output-on-failure
```

Тесты не зависят от GUI. Покрыты все 15 обязательных сценариев и публичный
API; соответствие тестов сценариям — [tests.md](tests.md).

## Типичные ошибки

| Симптом | Причина |
|---|---|
| Инструмент «мёртв» | `Tool{false}` и не активирован; либо подавлен `suppressWhileActive` |
| Клик срабатывает дважды | два активных инструмента в одной нише — нет эксклюзивной группы |
| Камера не двигается при MMB | контроллер камеры добавлен после инструмента, который первым берёт `acceptMouseDrag` |
| Хэндл не подсвечивается | контроллер не добавляет хит в `pick()` или `setRenderOptions` не читает `pickResult` |
| Drag не завершается | трекер вернул `false` из `update` — контракт требует `end`; проверь логику |
| Висячие ссылки при выходе | вид разрушен позже `ToolBox` — поменяй порядок членов |

## Не-цели

Библиотека не реализует ввод с клавиатуры/горячие клавиши (это слой
actions/commands), undo/redo, транзакции и выделение. Это обязанности
прикладного `Tool`.
