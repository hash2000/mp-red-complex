#pragma once
#include "Libs/BaseWidgets/editor/formatters/formatter_plugin.h"
#include <QMap>
#include <QStringList>
#include <memory>

class ExternalCliFormatterPlugin : public FormatterPlugin {
	Q_OBJECT
public:
	/// leadingArguments передаются перед аргументами из arguments:
	/// например, путь к скрипту форматтера при запуске через node.
	/// formatterProgram может быть именем программы без пути: тогда её, как
	/// и в консоли, ищет сам запуск по PATH.
	ExternalCliFormatterPlugin(
		const QString& mimeType,
		const QString& formatterProgram,
		const QMap<QString, QString>& arguments,
		const QStringList& leadingArguments = {});
	~ExternalCliFormatterPlugin() override;

	QString mimeType() const override;
	void formatAsync(const QString& text) override;
	void stop() override;

private:
	/// Запуск очередной попытки форматтера.
	void startAttempt();
	/// Есть ли ещё способ запуска, кроме уже испробованного.
	bool canRetry() const;

	class Private;
	std::unique_ptr<Private> d;
};
