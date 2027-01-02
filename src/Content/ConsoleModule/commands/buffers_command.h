#pragma once
#include "Libs/EngineAbstractions/scripting/i_command.h"

/// Выводит таблицу буферов текущего контекста.
///
/// Показываются видимые буферы: собственные и унаследованные. Для каждого
/// буфера — размер, mime-типы, число курсоров и занятость доступа писателя.
class BuffersCommand final : public ICommand {
public:
	explicit BuffersCommand(QObject* parent = nullptr);
	~BuffersCommand() override;

	QString name() const override;
	QString description() const override;
	QString help() const override;

	bool execute(std::shared_ptr<CommandContext> context) override;
};
