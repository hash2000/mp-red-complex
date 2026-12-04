#pragma once
#include <QString>
#include <QStringList>
#include <QVariant>

#include <memory>

class CommandContext;

/// Общие операции консольных команд над контекстом.
///
/// Параметры команды — собственные переменные её контекста, поэтому наличие
/// параметра проверяется по ownVariables(): переменная вызывающей стороны с
/// тем же именем не должна подменять аргумент.
namespace ConsoleContextCommands {

/// Контекст, с которым работает команда: параметр `context` (namespace) либо
/// вызывающая сторона — родитель контекста команды. nullptr — не найден.
std::shared_ptr<CommandContext> workingContext(
	const std::shared_ptr<CommandContext>& commandContext);

bool hasParameter(const std::shared_ptr<CommandContext>& context,
	const QString& name);
/// Значение параметра команды (собственная переменная её контекста).
QVariant parameterValue(const std::shared_ptr<CommandContext>& context,
	const QString& name);
QString stringParameter(const std::shared_ptr<CommandContext>& context,
	const QString& name, const QString& defaultValue = QString());
bool boolParameter(const std::shared_ptr<CommandContext>& context,
	const QString& name, bool defaultValue = false);

/// Mime-типы из параметра `mime`; разделители — запятая, точка с запятой,
/// вертикальная черта.
QStringList mimeTypesParameter(const std::shared_ptr<CommandContext>& context,
	const QStringList& defaultValue = { });

/// Значение QVariant по тексту и mime-типам: bool/integer/number/json
/// разбираются по типам, остальное остаётся строкой.
QVariant parseValue(const QString& text, const QStringList& mimeTypes);

/// Текст значения для консоли с учётом mime-типов. Объект `QVariantMap`
/// (например, `documents.active.context`) выводится компактным JSON.
QString valueText(const QVariant& value, const QStringList& mimeTypes);

/// Mime-типы строкой через запятую.
QString mimeTypeText(const QStringList& mimeTypes);

bool fail(const std::shared_ptr<CommandContext>& context, const QString& message);

} // namespace ConsoleContextCommands
