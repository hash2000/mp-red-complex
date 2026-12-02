#pragma once
#include "Libs/BaseWidgets/tree_view/i_tree_node.h"

#include <QList>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <memory>

class CommandContext;
class CommandController;

/// Скрипт узла, подготовленный к выполнению.
///
/// Скрипт — это значение свойства с mime-типом `application/x-mp-command`:
/// отдельных записей команд нет, значение свойства хранится в узле.
struct SystemRouterScriptPreview {
	QString propertyName;          ///< имя свойства-команды
	QString renderedScript;        ///< скрипт с подставленными параметрами
	QStringList missingParameters; ///< параметры, для которых нет значений
	/// Переменные-источники (`application/x-mp-context-variable-source`),
	/// которых нет в контексте выполнения.
	QStringList unresolvedContextVariables;
	QString error; ///< причина, по которой скрипт не выполнить
};

/// Сборка скриптов узла из его свойств.
namespace SystemRouterScript {

/// Скрипты узла: по одному preview на каждое свойство с mime-типом
/// `application/x-mp-command`.
/// @param context контекст выполнения: из него берутся значения переменных
///        для свойств с `application/x-mp-context-variable-source`.
QList<SystemRouterScriptPreview> forNode(const TreeNodePtr& node,
	const std::shared_ptr<CommandContext>& context = {});

/// Подставить значения параметров узла в блоки `{{имя}}`.
///
/// - `application/x-mp-command-parameter` — значение свойства;
/// - `application/x-mp-context-variable-source` — значение переменной
///   контекста, имя которой хранится в свойстве.
///
/// Для отсутствующего параметра вставляется `<<undefined>>`; его имя
/// добавляется в missingParameters. Для отсутствующей переменной-источника —
/// в unresolvedContextVariables.
QString render(const QString& script, const TreeNodePtr& node,
	const std::shared_ptr<CommandContext>& context,
	QStringList* missingParameters = nullptr,
	QStringList* unresolvedContextVariables = nullptr);

/// Форматирует значение параметра в синтаксис ParserValue по его mime-типам.
QString formatParameterValue(const QStringList& mimeTypes, const QVariant& value);

/// Выполнить подготовленный скрипт узла.
///
/// Создаёт дочерний контекст, переносит в него переменные узла
/// (`application/x-mp-context-variable`) и выполняет `preview.renderedScript`.
/// Сообщения об ошибках и предупреждения печатаются через контроллер.
/// @return true — команда выполнена.
bool execute(const TreeNodePtr& node, const SystemRouterScriptPreview& preview,
	const std::shared_ptr<CommandContext>& context, CommandController* controller);

} // namespace SystemRouterScript
