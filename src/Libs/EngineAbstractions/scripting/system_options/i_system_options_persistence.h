#pragma once

#include <QStringList>

#include <functional>

class CommandContext;
class SystemOptionsRegistry;

/// Абстракция хранилища системных параметров профиля. На desktop реализуется
/// поверх SystemOptionsStore/options.yaml (класс из desktop-цели RedComplexEngine);
/// на Android чат-клиент не хранит профильные options.yaml и работает без неё.
class ISystemOptionsPersistence {
public:
	virtual ~ISystemOptionsPersistence() = default;

	virtual bool load(const SystemOptionsRegistry& registry, CommandContext& context,
		const QStringList& excludedNames) = 0;
	virtual bool save(const SystemOptionsRegistry& registry,
		const CommandContext& context) = 0;
	virtual void setProfileChangedCallback(std::function<void()> callback) = 0;

	virtual int cleanupIntervalMs() const {
		return 30000;
	}
};
