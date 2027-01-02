#include "Content/UsersModule/services/users_options.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_option.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_options_registry.h"

#include <QString>

namespace UsersOptions {

void registerUsersSystemOptions(SystemOptionsRegistry& registry) {
	SystemOption ops;
	ops.name = QString::fromLatin1(kAuthKdfOpsLimit);
	ops.title = QStringLiteral("Проходы Argon2id по умолчанию");
	ops.description = QStringLiteral(
		"Сколько проходов выполнять при создании нового auth.enc. "
		"Больше — медленнее вход и выше стойкость к подбору.");
	ops.type = SystemOptionType::Integer;
	ops.defaultValue = 2;
	ops.minimum = 1;
	ops.maximum = 16;
	registry.registerOption(ops);

	SystemOption mem;
	mem.name = QString::fromLatin1(kAuthKdfMemLimit);
	mem.title = QStringLiteral("Память Argon2id по умолчанию, МиБ");
	mem.description = QStringLiteral(
		"Объём памяти для нового auth.enc. 64 МиБ — быстрый вход, "
		"256 МиБ — баланс, 1024 МиБ — максимальная защита.");
	mem.type = SystemOptionType::Integer;
	mem.defaultValue = 64;
	mem.minimum = 8;
	mem.maximum = 1024;
	registry.registerOption(mem);
}

} // namespace UsersOptions
