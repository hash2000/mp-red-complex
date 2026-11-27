#pragma once
#include <QString>
#include <QStringList>

#include <memory>

class CommandContext;
class ContextBuffer;

/// Общие операции команд работы с буферами контекста.
///
/// Параметры команды живут собственными переменными контекста команды,
/// поэтому наличие параметра проверяется по ownVariables(): одноимённая
/// переменная вызывающей стороны не должна подменять аргумент команды.
namespace ContextBufferCommands {

/// Контекст, в котором команда читает и изменяет буферы. Параметр `context`
/// задаёт namespace; по умолчанию это вызывающая сторона — родитель контекста
/// команды. nullptr — namespace не найден.
std::shared_ptr<CommandContext> workingContext(
	const std::shared_ptr<CommandContext>& commandContext);

/// Есть ли параметр у команды (собственная переменная её контекста).
bool hasParameter(const std::shared_ptr<CommandContext>& context, const QString& name);

QString stringParameter(const std::shared_ptr<CommandContext>& context,
	const QString& name, const QString& defaultValue = QString());
int intParameter(const std::shared_ptr<CommandContext>& context,
	const QString& name, int defaultValue = 0);
bool boolParameter(const std::shared_ptr<CommandContext>& context,
	const QString& name, bool defaultValue = false);

/// Mime-типы из параметра `mime`; разделители — запятая, точка с запятой
/// и вертикальная черта. Если параметра нет — `defaultValue`.
QStringList mimeTypesParameter(const std::shared_ptr<CommandContext>& context,
	const QStringList& defaultValue = { });

/// Кодировка по умолчанию для файловых буферов: системная настройка
/// `documents.text.encoding`, иначе UTF-8.
QString defaultEncoding(const std::shared_ptr<CommandContext>& context);

/// Текст из параметра `text` либо из видимой переменной, имя которой задано
/// параметром `from`. false — не задано ни то, ни другое.
bool textArgument(const std::shared_ptr<CommandContext>& context,
	QString& text, QString& error);

/// Вывести ошибку в консоль и вернуть false.
bool fail(const std::shared_ptr<CommandContext>& context, const QString& message);

/// Имя буфера из обязательного параметра `name`.
bool bufferNameArgument(const std::shared_ptr<CommandContext>& context,
	QString& name);

/// RAII-доступ писателя к общему буферу на время команды.
///
/// Команда, меняющая содержимое, обязана получить эксклюзивный доступ:
/// иначе правка шла бы одновременно с редактором-писателем. Владелец —
/// контекст команды; доступ освобождается в деструкторе.
class BufferWriteGuard {
public:
	BufferWriteGuard(const std::shared_ptr<ContextBuffer>& buffer,
		const void* owner);
	~BufferWriteGuard();

	BufferWriteGuard(const BufferWriteGuard&) = delete;
	BufferWriteGuard& operator=(const BufferWriteGuard&) = delete;

	bool acquired() const;

private:
	std::shared_ptr<ContextBuffer> buffer;
	const void* owner = nullptr;
	bool hasAccess = false;
};

} // namespace ContextBufferCommands
