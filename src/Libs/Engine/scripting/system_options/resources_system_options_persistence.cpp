#include "Libs/Engine/scripting/system_options/resources_system_options_persistence.h"

#include "Libs/Engine/scripting/system_options/system_options_store.h"
#include "Libs/Resources/resources.h"

ResourcesSystemOptionsPersistence::ResourcesSystemOptionsPersistence(
	Resources* resources)
	: resources(resources) {
}

bool ResourcesSystemOptionsPersistence::load(const SystemOptionsRegistry& registry,
	CommandContext& context, const QStringList& excludedNames) {
	return resources ? SystemOptionsStore::load(*resources, registry, context,
		excludedNames) : false;
}

bool ResourcesSystemOptionsPersistence::save(const SystemOptionsRegistry& registry,
	const CommandContext& context) {
	return resources ? SystemOptionsStore::save(*resources, registry, context) : false;
}

void ResourcesSystemOptionsPersistence::setProfileChangedCallback(
	std::function<void()> callback) {
	if (!resources) {
		return;
	}
	resources->setProfileChangedCallback(
		[callback = std::move(callback)](const QString&) {
			if (callback) {
				callback();
			}
		});
}

int ResourcesSystemOptionsPersistence::cleanupIntervalMs() const {
	if (!resources) {
		return ISystemOptionsPersistence::cleanupIntervalMs();
	}
	const int interval = resources->Variables.get(
		QStringLiteral("command.context.cleanupIntervalMs"), 30000).toInt();
	return interval > 0 ? interval : ISystemOptionsPersistence::cleanupIntervalMs();
}
