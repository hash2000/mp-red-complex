#pragma once
#include "Libs/EngineAbstractions/scripting/i_command.h"

/// Чтение и запись переменной текущего контекста.
///
/// Действия (`action`):
/// - `get` (по умолчанию) — показать значение и mime-типы переменной;
/// - `set` — записать значение из параметра `value` (mime — `mime`);
/// - `set-many` — перезаписать значения нескольких переменных контекста
///   значениями из контекста-источника (по умолчанию — вызывающая сторона);
/// - `remove` — удалить собственную переменную контекста.
class VariableCommand final : public ICommand {
public:
	explicit VariableCommand(QObject* parent = nullptr);
	~VariableCommand() override;

	QString name() const override;
	QString description() const override;
	QString help() const override;

	bool execute(std::shared_ptr<CommandContext> context) override;

private:
	bool getVariable(const std::shared_ptr<CommandContext>& context);
	bool setVariable(const std::shared_ptr<CommandContext>& context);
	bool setManyVariables(const std::shared_ptr<CommandContext>& context);
	bool removeVariable(const std::shared_ptr<CommandContext>& context);
};
