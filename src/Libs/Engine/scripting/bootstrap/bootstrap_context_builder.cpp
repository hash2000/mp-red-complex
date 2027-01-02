#include "Libs/Engine/scripting/bootstrap/bootstrap_context_builder.h"
#include "Libs/Engine/scripting/bootstrap/bootstrap_config.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"

#include <QDebug>

#include <map>
#include <utility>

namespace {

constexpr const char* kDatabaseContextName = "database";
constexpr const char* kDatabaseTypesContextName = "types";
constexpr const char* kDatabaseTypesNamespace = ".database.types";
constexpr const char* kWalCheckIntervalVariable = "wal.checkInterval";
constexpr const char* kWalMaxSizeMbVariable = "wal.maxSizeMb";

} // namespace

class BootstrapContextBuilder::Private {
public:
	Private(BootstrapContextBuilder* parent, CommandController* commandController)
		: q(parent)
		, commandController(commandController) {}

	BootstrapContextBuilder* q;
	CommandController* commandController;

	// Владение контекстами: в CommandController они хранятся слабыми ссылками.
	std::shared_ptr<CommandContext> databaseContext;
	std::shared_ptr<CommandContext> databaseTypesContext;
	std::map<QString, std::shared_ptr<CommandContext>> databaseTypes;
};

BootstrapContextBuilder::BootstrapContextBuilder(CommandController* commandController)
	: d(std::make_unique<Private>(this, commandController)) {
}

BootstrapContextBuilder::~BootstrapContextBuilder() = default;

void BootstrapContextBuilder::reload(const BootstrapConfig::Config& config) {
	if (!d->commandController) {
		qWarning() << "BootstrapContextBuilder: command controller is not available";
		return;
	}

	const auto globalContext = d->commandController->globalContext();
	if (!globalContext) {
		qWarning() << "BootstrapContextBuilder: global context is not available";
		return;
	}

	// При первом вызове создаём корневые контексты `.database.types`.
	if (!d->databaseContext) {
		d->databaseContext = globalContext->createScopedContext(
			QString::fromLatin1(kDatabaseContextName));
	}
	if (!d->databaseTypesContext) {
		d->databaseTypesContext = d->databaseContext->createScopedContext(
			QString::fromLatin1(kDatabaseTypesContextName));
	}

	std::map<QString, std::shared_ptr<CommandContext>> actualTypes;

	for (const auto& databaseType : config.databaseTypes) {
		if (databaseType.name.isEmpty()) {
			qWarning() << "BootstrapContextBuilder: database type without a name";
			continue;
		}

		// Переиспользуем существующий контекст или создаём новый.
		const auto existing = d->databaseTypes.find(databaseType.name);
		auto context = (existing != d->databaseTypes.end())
			? existing->second
			: d->databaseTypesContext->createScopedContext(databaseType.name);

		// Обновляем переменные из описания типа: вначале открываем для записи
		// (режим Lazy), затем закрываем для дальнейших изменений (ReadOnly).
		context->setVariablesMode(CommandContext::VariablesMode::Lazy);
		context->setVariable("description", databaseType.description);
		context->setVariable("encrypted", databaseType.encrypted);
		QVariantList migrations;
		for (const auto& migration : databaseType.migrations) {
			QVariantMap item;
			item.insert("version", QVariant::fromValue(migration.version));
			item.insert("description", migration.description);
			item.insert("up", migration.up);
			item.insert("down", migration.down);
			migrations.append(item);
		}
		context->setVariable("migrations", migrations);
		context->setVariable(QString::fromLatin1(kWalCheckIntervalVariable),
			databaseType.wal.checkInterval);
		context->setVariable(QString::fromLatin1(kWalMaxSizeMbVariable),
			databaseType.wal.maxSizeMb);
		for (const auto& [name, value] : databaseType.settings) {
			context->setVariable(name, value);
		}
		context->setVariablesMode(CommandContext::VariablesMode::ReadOnly);

		actualTypes[databaseType.name] = context;

		qDebug() << "Bootstrap context:" << context->nameSpace()
			<< kWalCheckIntervalVariable << databaseType.wal.checkInterval
			<< kWalMaxSizeMbVariable << databaseType.wal.maxSizeMb;
	}

	// Типы, которых больше нет в конфигурации, отпускаем.
	d->databaseTypes = std::move(actualTypes);
}
