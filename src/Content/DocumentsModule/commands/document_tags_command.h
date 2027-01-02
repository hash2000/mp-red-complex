#pragma once
#include "Libs/EngineAbstractions/scripting/i_command.h"

/// Команда управления тегами классов документов (база `documents`).
///
/// action=open — открыть документ «Теги документов» для выбранного класса;
/// action=list — показать теги; action=set — заменить набор тегов класса.
class DocumentTagsCommand final : public ICommand {
	Q_OBJECT
public:
	explicit DocumentTagsCommand(QObject* parent = nullptr);
	~DocumentTagsCommand() override;

	QString name() const override;
	QString description() const override;
	QString help() const override;

	bool execute(std::shared_ptr<CommandContext> context) override;
};
