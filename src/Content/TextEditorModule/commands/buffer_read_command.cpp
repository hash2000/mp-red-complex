#include "Content/TextEditorModule/commands/buffer_read_command.h"
#include "Content/TextEditorModule/commands/context_buffer_command_support.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_buffer.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

namespace {

using ContextBufferCommands::boolParameter;
using ContextBufferCommands::fail;
using ContextBufferCommands::hasParameter;
using ContextBufferCommands::stringParameter;

/// Буфер по параметру `name` и рабочий контекст команды.
std::shared_ptr<ContextBuffer> resolveBuffer(
	const std::shared_ptr<CommandContext>& context,
	std::shared_ptr<CommandContext>* owner) {
	QString name;
	if (!ContextBufferCommands::bufferNameArgument(context, name)) {
		return nullptr;
	}

	const auto working = ContextBufferCommands::workingContext(context);
	if (owner) {
		*owner = working;
	}
	if (!working) {
		fail(context, QStringLiteral("Не найден контекст буферов"));
		return nullptr;
	}

	const auto buffer = working->buffer(name);
	if (!buffer) {
		fail(context, QStringLiteral("Буфер '%1' не найден в %2")
			.arg(name, working->nameSpace()));
	}
	return buffer;
}

/// Кладёт результат в переменную `to` рабочего контекста; false — запись
/// запрещена (контекст только для чтения).
bool storeVariable(const std::shared_ptr<CommandContext>& context,
	const std::shared_ptr<CommandContext>& owner, const QVariant& value,
	bool copyMimeTypes = true) {
	const QString target = stringParameter(context, QStringLiteral("to")).trimmed();
	if (target.isEmpty()) {
		return false;
	}

	if (!owner->setVariable(target, value)) {
		return false;
	}

	// Mime-типы результата повторяют набор буфера (для размера — нет).
	if (copyMimeTypes) {
		const QStringList mimeTypes = owner->bufferMimeTypes(
			stringParameter(context, QStringLiteral("name")).trimmed());
		if (!mimeTypes.isEmpty()) {
			owner->setVariableMimeTypes(target, mimeTypes);
		}
	}
	return true;
}

QString targetName(const std::shared_ptr<CommandContext>& commandContext) {
	const QString requested = stringParameter(commandContext,
		QStringLiteral("target-context")).trimmed();
	if (requested.isEmpty()) {
		return QString();
	}

	QString nameSpace = requested;
	if (!nameSpace.startsWith(QLatin1Char('.'))) {
		nameSpace.prepend(QLatin1Char('.'));
	}

	return nameSpace;
}

} // namespace

BufferReadCommand::BufferReadCommand(QObject* parent) : ICommand(parent) {
}

BufferReadCommand::~BufferReadCommand() = default;

QString BufferReadCommand::name() const {
	return QStringLiteral("buffer-read");
}

QString BufferReadCommand::description() const {
	return QStringLiteral("Читает буфер контекста по установленным курсорам");
}

QString BufferReadCommand::help() const {
	return QStringLiteral(
		"buffer-read action=<действие>, name=<буфер>[, context=<namespace>]\n"
		"\n"
		"Чтение выполняется по выделению всех курсоров буфера.\n"
		"\n"
		"Действия:\n"
		"  text  — выделенный текст (all=true — весь буфер);\n"
		"          to=<переменная> — записать в переменную, иначе печать\n"
		"  lines — выделение построчно (QStringList); to=<переменная>\n"
		"  size  — размер выделения в символах; to=<переменная>\n"
		"  into  — положить выделение в другой буфер: target=<имя>[, target-context=]\n"
		"\n"
		"Примеры:\n"
		"  buffer-read action=size, name=doc\n"
		"  buffer-read action=text, name=doc, to=data\n"
		"  buffer-read action=lines, name=doc, to=rows\n"
		"  buffer-read action=into, name=doc, target=backup");
}

bool BufferReadCommand::execute(std::shared_ptr<CommandContext> context) {
	if (!context || !context->commandController()) {
		return false;
	}

	QString action = stringParameter(context, QStringLiteral("action"))
		.trimmed().toLower();
	if (action.isEmpty()) {
		action = QStringLiteral("text");
	}

	if (action == QLatin1String("text")) {
		return readText(context);
	}
	if (action == QLatin1String("lines")) {
		return readLines(context);
	}
	if (action == QLatin1String("size")) {
		return readSize(context);
	}
	if (action == QLatin1String("into")) {
		return readIntoBuffer(context);
	}

	return fail(context,
		QStringLiteral("Неизвестное действие buffer-read: %1").arg(action));
}

bool BufferReadCommand::readText(const std::shared_ptr<CommandContext>& context) {
	std::shared_ptr<CommandContext> owner;
	const auto buffer = resolveBuffer(context, &owner);
	if (!buffer) {
		return false;
	}

	const bool all = boolParameter(context, QStringLiteral("all"));
	const QString value = all ? buffer->text() : buffer->selectionText();

	if (hasParameter(context, QStringLiteral("to"))) {
		if (!storeVariable(context, owner, value)) {
			return fail(context, QStringLiteral(
				"Не удалось записать переменную '%1' в контекст %2")
				.arg(stringParameter(context, QStringLiteral("to")),
					owner->nameSpace()));
		}

		context->commandController()->printSuccess(
			QStringLiteral("Прочитано символов: %1").arg(value.size()));
		return true;
	}

	if (value.isEmpty() && !buffer->hasSelection() && !all) {
		context->commandController()->print(
			QStringLiteral("Выделение пусто (all=true — читать весь буфер)"));
		return true;
	}

	context->commandController()->print(value);
	return true;
}

bool BufferReadCommand::readLines(const std::shared_ptr<CommandContext>& context) {
	std::shared_ptr<CommandContext> owner;
	const auto buffer = resolveBuffer(context, &owner);
	if (!buffer) {
		return false;
	}

	const bool all = boolParameter(context, QStringLiteral("all"));
	const QStringList value = all ? buffer->lines() : buffer->selectionLines();

	if (hasParameter(context, QStringLiteral("to"))) {
		if (!storeVariable(context, owner, QVariant::fromValue(value))) {
			return fail(context, QStringLiteral(
				"Не удалось записать переменную '%1' в контекст %2")
				.arg(stringParameter(context, QStringLiteral("to")),
					owner->nameSpace()));
		}

		context->commandController()->printSuccess(
			QStringLiteral("Прочитано строк: %1").arg(value.size()));
		return true;
	}

	if (value.isEmpty() && !buffer->hasSelection() && !all) {
		context->commandController()->print(
			QStringLiteral("Выделение пусто (all=true — читать весь буфер)"));
		return true;
	}

	for (const QString& line : value) {
		context->commandController()->print(line);
	}
	return true;
}

bool BufferReadCommand::readSize(const std::shared_ptr<CommandContext>& context) {
	std::shared_ptr<CommandContext> owner;
	const auto buffer = resolveBuffer(context, &owner);
	if (!buffer) {
		return false;
	}

	const bool all = boolParameter(context, QStringLiteral("all"));
	const int value = all ? buffer->characterCount() : buffer->selectionSize();

	if (hasParameter(context, QStringLiteral("to"))) {
		if (!storeVariable(context, owner, value, false)) {
			return fail(context, QStringLiteral(
				"Не удалось записать переменную '%1' в контекст %2")
				.arg(stringParameter(context, QStringLiteral("to")),
					owner->nameSpace()));
		}
	}

	context->commandController()->printSuccess(
		all
			? QStringLiteral("Символов в буфере: %1").arg(value)
			: QStringLiteral("Символов в выделении: %1").arg(value));
	return true;
}

bool BufferReadCommand::readIntoBuffer(const std::shared_ptr<CommandContext>& context) {
	std::shared_ptr<CommandContext> owner;
	const auto buffer = resolveBuffer(context, &owner);
	if (!buffer) {
		return false;
	}

	const QString target = stringParameter(context, QStringLiteral("target")).trimmed();
	if (target.isEmpty()) {
		return fail(context, QStringLiteral(
			"Не задано имя буфера-получателя: укажите target=..."));
	}

	const bool all = boolParameter(context, QStringLiteral("all"));
	const QString value = all ? buffer->text() : buffer->selectionText();
	if (!all && !buffer->hasSelection()) {
		return fail(context, QStringLiteral(
			"Выделение пусто: нечего читать в другой буфер"));
	}

	std::shared_ptr<CommandContext> destination = owner;
	const QString nameSpace = targetName(context);
	if (!nameSpace.isEmpty()) {
		destination = context->context(nameSpace);
		if (!destination) {
			return fail(context, QStringLiteral(
				"Не найден контекст-получатель %1")
				.arg(stringParameter(context, QStringLiteral("target-context"))));
		}
	}

	auto targetBuffer = destination->buffer(target);
	if (!targetBuffer) {
		targetBuffer = std::make_shared<ContextBuffer>();
		targetBuffer->setMimeTypes(buffer->mimeTypes());
		if (!destination->setBuffer(target, targetBuffer)) {
			return fail(context, QStringLiteral(
				"Не удалось создать буфер '%1' в контексте %2")
				.arg(target, destination->nameSpace()));
		}
	}

	// Получатель мог быть занят редактором-писателем: команда получает
	// доступ на время записи и отпускает его в деструкторе guard.
	ContextBufferCommands::BufferWriteGuard access(targetBuffer, context.get());
	if (!access.acquired()) {
		return fail(context, QStringLiteral(
			"Буфер '%1' занят другим писателем: запись недоступна").arg(target));
	}

	if (!targetBuffer->setText(value)) {
		return fail(context, QStringLiteral(
			"Не удалось записать буфер '%1'").arg(target));
	}

	context->commandController()->printSuccess(
		QStringLiteral("Выделение прочитано в буфер '%1' контекста %2: строк %3")
			.arg(target, destination->nameSpace())
			.arg(targetBuffer->lineCount()));
	return true;
}
