#pragma once

#include "Libs/EngineAbstractions/scripting/system_options/i_system_options_persistence.h"

class Resources;

/// Desktop-адаптер ISystemOptionsPersistence поверх Resources и options.yaml.
class ResourcesSystemOptionsPersistence final : public ISystemOptionsPersistence {
public:
	explicit ResourcesSystemOptionsPersistence(Resources* resources);

	bool load(const SystemOptionsRegistry& registry, CommandContext& context,
		const QStringList& excludedNames) override;
	bool save(const SystemOptionsRegistry& registry,
		const CommandContext& context) override;
	void setProfileChangedCallback(std::function<void()> callback) override;
	int cleanupIntervalMs() const override;

private:
	Resources* resources = nullptr;
};
