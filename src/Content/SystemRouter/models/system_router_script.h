#pragma once
#include "Libs/BaseWidgets/tree_view/i_tree_node.h"

#include <QList>
#include <QString>

#include <memory>

class CommandContext;
class CommandController;

/// Скрипт узла, подготовленный к выполнению.
///
/// Скрипт — это значение свойства с mime-типом `application/x-mp-command`:
/// отдельных записей команд нет, значение свойства хранится в узле.
struct SystemRouterScriptPreview {
	QString propertyName; ///< имя свойства-команды
	/// Текст скрипта как он сохранён в узле. Подстановка значений параметров
	/// и переменных контекста выполняется `CommandProcessor` при запуске.
	QString script;
	QString error; ///< причина, по которой скрипт не выполнить
};

/// Сборка скриптов узла из его свойств.
namespace SystemRouterScript {

/// Скрипты узла: по одному preview на каждое свойство с mime-типом
/// `application/x-mp-command`.
QList<SystemRouterScriptPreview> forNode(const TreeNodePtr& node);

/// Выполнить скрипт узла.
///
/// Создаёт дочерний контекст и переносит в него параметры узла, чтобы
/// `CommandProcessor` подставил их значения в блоки `{{имя}}`:
/// - `application/x-mp-command-parameter` и
///   `application/x-mp-context-variable` — значение свойства;
/// - `application/x-mp-context-variable-source` — значение переменной
///   контекста, имя которой хранится в свойстве.
///
/// Сообщения об ошибках печатаются через контроллер.
/// @return true — команда выполнена.
bool execute(const TreeNodePtr& node, const SystemRouterScriptPreview& preview,
	const std::shared_ptr<CommandContext>& context, CommandController* controller);

} // namespace SystemRouterScript
