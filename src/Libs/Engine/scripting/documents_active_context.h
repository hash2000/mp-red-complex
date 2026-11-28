#pragma once
#include <QString>

#include <memory>

class CommandContext;

/// Глобальная переменная `documents.active.context`: контекст активного
/// документа — того, который выбран в центральной области.
///
/// Значение переменной — объект, поле `namespace` которого хранит полное имя
/// контекста активного документа (`documents.active.context.namespace`).
/// Панель свойств берёт из неё контекст, состояние которого сохраняется в
/// узле дерева маршрутизатора.
namespace DocumentsActiveContext {

/// Имя переменной глобального контекста.
QString variableName();

/// Ключ полного имени контекста внутри значения переменной.
QString namespaceKey();

/// Записать активный документ в глобальную переменную.
/// Пустое имя контекста очищает значение (активного документа нет).
void set(const std::shared_ptr<CommandContext>& globalContext, const QString& nameSpace);

/// Полное имя контекста активного документа. Пустая строка — активного
/// документа нет либо переменная ещё не создана.
QString nameSpace(const std::shared_ptr<CommandContext>& globalContext);

} // namespace DocumentsActiveContext
