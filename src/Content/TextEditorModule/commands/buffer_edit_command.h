#pragma once
#include "Libs/EngineAbstractions/scripting/i_command.h"

/// Правка содержимого буфера контекста TextEditorModule.
///
/// Правка выполняется относительно всех курсоров буфера: выделения
/// заменяются вставленным текстом, без выделения текст вставляется в каретку.
/// Действия (`action`):
/// - `insert` / `replace` — вставить текст (`text`/`from`), заменив выделение;
/// - `delete` — удалить выделение, иначе символ вперёд у каждого курсора;
/// - `backspace` — удалить выделение, иначе символ назад;
/// - `replace-range` — заменить диапазон (`start-line`, `start-column`,
///   `end-line`, `end-column`, `text`/`from`);
/// - `append` — дописать текст в конец буфера.
class BufferEditCommand final : public ICommand {
public:
	explicit BufferEditCommand(QObject* parent = nullptr);
	~BufferEditCommand() override;

	QString name() const override;
	QString description() const override;
	QString help() const override;

	bool execute(std::shared_ptr<CommandContext> context) override;

private:
	bool insertText(const std::shared_ptr<CommandContext>& context);
	bool deleteText(const std::shared_ptr<CommandContext>& context, bool backwards);
	bool replaceRange(const std::shared_ptr<CommandContext>& context);
	bool appendText(const std::shared_ptr<CommandContext>& context);
};
