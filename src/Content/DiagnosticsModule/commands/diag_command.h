#pragma once
#include "Libs/EngineAbstractions/scripting/i_command.h"

/// Команда диагностики: состояние, журнал, архив, отправка, проверка отчёта
/// о падении, открытие документа «Диагностика».
class DiagCommand final : public ICommand {
	Q_OBJECT

public:
	explicit DiagCommand(QObject* parent = nullptr);

	QString name() const override;
	QString description() const override;
	QString help() const override;

	bool execute(std::shared_ptr<CommandContext> context) override;
};
