#pragma once
#include "Libs/EngineAbstractions/scripting/i_command.h"

/// Чтение буфера контекста TextEditorModule относительно его курсоров.
///
/// Действия (`action`):
/// - `text` — выделенный текст (`all=true` — весь буфер); `to=<переменная>`
///   кладёт результат в переменную, иначе печатает в консоль;
/// - `lines` — выделение построчно (`QStringList` в переменную `to`);
/// - `size` — размер выделения в символах;
/// - `into` — положить выделение в другой буфер (`target`, `target-context`);
///   существующий получатель заменяется, отсутствующий — создаётся.
class BufferReadCommand final : public ICommand {
public:
	explicit BufferReadCommand(QObject* parent = nullptr);
	~BufferReadCommand() override;

	QString name() const override;
	QString description() const override;
	QString help() const override;

	bool execute(std::shared_ptr<CommandContext> context) override;

private:
	bool readText(const std::shared_ptr<CommandContext>& context);
	bool readLines(const std::shared_ptr<CommandContext>& context);
	bool readSize(const std::shared_ptr<CommandContext>& context);
	bool readIntoBuffer(const std::shared_ptr<CommandContext>& context);
};
