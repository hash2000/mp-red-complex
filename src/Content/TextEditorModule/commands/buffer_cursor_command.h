#pragma once
#include "Libs/EngineAbstractions/scripting/i_command.h"

/// Управление курсорами буфера контекста TextEditorModule.
///
/// Набор курсоров хранится в буфере, и каждое действие применяется сразу ко
/// всем курсорам: конкретный курсор не выбирается. Действия (`action`):
/// - `set` — заменить набор одним курсором (`line`, `column`, якорь);
/// - `add` — добавить курсор или переместить курсор этой строки;
/// - `remove` — удалить курсор указанной строки (`line`);
/// - `clear` — один курсор в начале буфера;
/// - `list` — таблица курсоров;
/// - `line-start` / `line-end` — в начало/конец строк каждого курсора;
/// - `to` — в конкретную позицию (`line`, `column`);
/// - `by` — относительно текущего места (`lines`, `columns`);
/// - `select-all` — выделить весь буфер.
///
/// `select=true` сохраняет якорь — курсоры перемещаются с выделением.
class BufferCursorCommand final : public ICommand {
public:
	explicit BufferCursorCommand(QObject* parent = nullptr);
	~BufferCursorCommand() override;

	QString name() const override;
	QString description() const override;
	QString help() const override;

	bool execute(std::shared_ptr<CommandContext> context) override;

private:
	bool setCursor(const std::shared_ptr<CommandContext>& context);
	bool addCursor(const std::shared_ptr<CommandContext>& context);
	bool removeCursor(const std::shared_ptr<CommandContext>& context);
	bool clearCursors(const std::shared_ptr<CommandContext>& context);
	bool listCursors(const std::shared_ptr<CommandContext>& context);
	bool moveCursors(const std::shared_ptr<CommandContext>& context,
		const QString& action);
};
