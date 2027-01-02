#pragma once
#include "Libs/EngineAbstractions/scripting/i_command.h"

/// Команда `collab-diagnostics`: сводка сети, сервисов, блокировок и метрик.
class CollabDiagnosticsCommand final : public ICommand {
	Q_OBJECT

public:
	explicit CollabDiagnosticsCommand(QObject* parent = nullptr);

	QString name() const override;
	QString description() const override;
	QString help() const override;
	bool execute(std::shared_ptr<CommandContext> context) override;
};
