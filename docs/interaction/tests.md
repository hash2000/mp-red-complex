# Тесты Interaction

Тесты не зависят от GUI: собственный минимальный harness
(`tests/interaction/test_framework.*`) и контроллеры-шпионы
(`tests/interaction/test_support.h`).

```bash
cmake --build build/x64-Clang-Debug --target TestInteraction
ctest --test-dir build/x64-Clang-Debug -R TestInteraction --output-on-failure
```

## Соответствие обязательным сценариям

| # | Сценарий | Тест |
|---|---|---|
| 1 | `pick`: fan-out трёх активных | `test_chain_pick_fanout_in_order` |
| 2 | `mouseDown/Up/Move/Scroll/modifierKeyChange/render/setRenderOptions` | `test_chain_void_handlers_fanout` |
| 3 | неактивный контроллер невидим | `test_chain_inactive_controller_is_invisible` |
| 4 | `mouseClick`: short-circuit | `test_chain_click_short_circuit` |
| 5 | `mouseDoubleClick`, drag, gesture, drop, cancel | `test_chain_short_circuit_handlers` |
| 6 | эксклюзивная группа | `test_exclusive_tool_group` |
| 7 | `suppressWhileActive` и восстановление | `test_suppress_while_active_restores_previous_state`, `test_suppressed_tool_cannot_stay_active` |
| 8 | `toggleTool` дважды | `test_toggle_tool_twice_empties_modal_stack` |
| 9 | drag: `update`/`end`, `dragging()` | `test_drag_lifecycle_update_and_end` |
| 10 | деактивация владельца drag | `test_deactivate_owner_cancels_drag_first`, `test_direct_tool_deactivate_cancels_drag` |
| 11 | `cancel()` без drag | `test_cancel_order_drag_chain_modal` |
| 12 | `disable()` / `enable()` | `test_disable_ignores_everything` |
| 13 | пикинг: базовые хиты + хэндл | `test_view_pick_result_rule_g`, `test_pick_result_sorting_and_error` |
| 14 | DnD отвергнут всеми | `test_drop_rejected_by_all_keeps_state` |
| 15 | `ToolControllerGroup` | `test_tool_controller_group_delegates_with_inner_priority` |

Дополнительно покрыты `InputState`, Qt-сигналы `Tool`, `PickResult`,
`ToolChain` (включая move), `ToolBox` (DnD, жесты, модальный стек, рендер),
`ViewConnector` (события, drag, DnD, cancel).
