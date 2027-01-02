#pragma once
#include "Libs/EngineAbstractions/scripting/i_command.h"

/// Выводит таблицу переменных текущего контекста.
///
/// Показываются видимые переменные: собственные и унаследованные от базовых
/// контекстов. Параметр `context` задаёт namespace другого контекста.
class VariablesCommand final : public ICommand {
public:
	explicit VariablesCommand(QObject* parent = nullptr);
	~VariablesCommand() override;

	QString name() const override;
	QString description() const override;
	QString help() const override;

	bool execute(std::shared_ptr<CommandContext> context) override;
};
