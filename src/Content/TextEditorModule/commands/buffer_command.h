#pragma once
#include "Libs/EngineAbstractions/scripting/i_command.h"

/// Управление именованными буферами контекста TextEditorModule.
///
/// Действия (`action`):
/// - `create` — создать (или заменить) буфер; текст — `text`/`from`,
///   mime-типы — `mime`;
/// - `remove` — удалить собственный буфер;
/// - `list` — таблица видимых буферов контекста;
/// - `info` — сведения об одном буфере;
/// - `copy` — полная независимая копия буфера под новым именем
///   (существующий получатель заменяется);
/// - `share` — передать тот же буфер по ссылке в другой контекст
///   (`target-context`) под именем `target`;
/// - `load` — загрузить файл построчно (`path`, `encoding`);
/// - `save` — сохранить буфер в файл (`path`; по умолчанию путь источника);
/// - `clear` — очистить содержимое, оставив одну пустую строку;
/// - `set-text` — заменить содержимое (`text`/`from`);
/// - `set-mime` — заменить набор mime-типов (`mime`).
///
/// Рабочий контекст задаёт параметр `context` (namespace); по умолчанию —
/// вызывающая сторона. Буферы передаются по ссылке, поэтому `share`
/// и последующая правка видны во всех контекстах-владельцах, а `copy`
/// создаёт независимую копию.
class BufferCommand final : public ICommand {
public:
	explicit BufferCommand(QObject* parent = nullptr);
	~BufferCommand() override;

	QString name() const override;
	QString description() const override;
	QString help() const override;

	bool execute(std::shared_ptr<CommandContext> context) override;

private:
	bool executeAction(const std::shared_ptr<CommandContext>& context,
		const QString& action);
	bool createBuffer(const std::shared_ptr<CommandContext>& context);
	bool copyBuffer(const std::shared_ptr<CommandContext>& context);
	bool shareBuffer(const std::shared_ptr<CommandContext>& context);
	bool loadBuffer(const std::shared_ptr<CommandContext>& context);
	bool saveBuffer(const std::shared_ptr<CommandContext>& context);
	bool listBuffers(const std::shared_ptr<CommandContext>& context);
	bool showBuffer(const std::shared_ptr<CommandContext>& context);
	bool setBufferText(const std::shared_ptr<CommandContext>& context);
	bool setBufferMime(const std::shared_ptr<CommandContext>& context);
	bool removeBuffer(const std::shared_ptr<CommandContext>& context);
	bool clearBuffer(const std::shared_ptr<CommandContext>& context);
};
