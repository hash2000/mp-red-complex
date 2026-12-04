#pragma once

/// Имена команд, сохраняющих состояние документа.
///
/// Реализация живёт в модуле SystemRouter, а вызывают её документы и панель
/// свойств по имени из общего реестра команд, поэтому имя — часть контракта
/// Engine и модуля.
namespace DocumentStateCommands {

/// Сохранить состояние контекста документа в узел SystemRouter.
///
/// Параметр команды `context` — namespace контекста документа: из него
/// команда и диалог читают переменные, которые нужно сохранить. Значение
/// узла — команда `documents action=create, target=<класс документа>`, поэтому
/// запуск узла открывает виджет заново с сохранёнными параметрами.
inline constexpr const char* kSaveNode = "system-router-save-node";

} // namespace DocumentStateCommands
