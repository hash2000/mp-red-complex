#include "Content/CollabModule/services/collab_options.h"
#include "Libs/Engine/scripting/system_options/system_option.h"
#include "Libs/Engine/scripting/system_options/system_options_registry.h"

namespace {

void registerCollabOption(SystemOptionsRegistry& registry, const char* name,
	const QString& title, const QString& description, SystemOptionType type,
	const QVariant& value) {
	SystemOption option;
	option.name = QString::fromLatin1(name);
	option.title = title;
	option.description = description;
	option.type = type;
	option.defaultValue = value;
	registry.registerOption(option);
}

void registerCollabIntOption(SystemOptionsRegistry& registry, const char* name,
	const QString& title, const QString& description, int defaultValue,
	int minimum, int maximum) {
	SystemOption option;
	option.name = QString::fromLatin1(name);
	option.title = title;
	option.description = description;
	option.type = SystemOptionType::Integer;
	option.defaultValue = defaultValue;
	option.minimum = minimum;
	option.maximum = maximum;
	registry.registerOption(option);
}

void registerCollabEnumOption(SystemOptionsRegistry& registry, const char* name,
	const QString& title, const QString& description, const QStringList& values,
	const QStringList& valueTitles, const QString& defaultValue) {
	SystemOption option;
	option.name = QString::fromLatin1(name);
	option.title = title;
	option.description = description;
	option.type = SystemOptionType::Enum;
	option.values = values;
	option.valueTitles = valueTitles;
	option.defaultValue = defaultValue;
	registry.registerOption(option);
}

} // namespace

void registerCollabSystemOptions(SystemOptionsRegistry& registry) {
	registerCollabOption(registry, SystemOptions::kCollabEnabled,
		QStringLiteral("Сетевой режим"),
		QStringLiteral("Включает сервер и сетевые сервисы. По умолчанию выключено."),
		SystemOptionType::Boolean, false);

	registerCollabIntOption(registry, SystemOptions::kCollabListenPort,
		QStringLiteral("Порт узла"),
		QStringLiteral("Порт прослушивания; 0 — выбрать эфемерный (49152–65000)."),
		SystemOptions::kCollabListenPortDefault, 0, 65535);

	registerCollabOption(registry, SystemOptions::kCollabDiscovery,
		QStringLiteral("Обнаружение в локальной сети"),
		QStringLiteral("Рассылать маяк узла в локальной сети."),
		SystemOptionType::Boolean, true);

	registerCollabIntOption(registry, SystemOptions::kCollabMaxPeers,
		QStringLiteral("Предел пиров узла"),
		QStringLiteral("Сколько одновременных подключений держит узел. Лимит узла, "
			"не сервиса; выше 24 для звезды нужны AOI и запас канала."),
		SystemOptions::kCollabMaxPeersDefault,
		SystemOptions::kCollabMaxPeersMinimum,
		SystemOptions::kCollabMaxPeersMaximum);

	registerCollabOption(registry, SystemOptions::kCollabDefaultNamePattern,
		QStringLiteral("Шаблон имени сервиса"),
		QStringLiteral("{user} — имя пользователя, {document} — заголовок документа."),
		SystemOptionType::Text,
		QString::fromLatin1(SystemOptions::kCollabDefaultNamePatternDefault));

	registerCollabEnumOption(registry, SystemOptions::kCollabAutoStandby,
		QStringLiteral("Роль заместителя"),
		QStringLiteral("Когда держать резервную копию сервиса, если назначен заместителем."),
		{ QString::fromLatin1(SystemOptions::kCollabAutoStandbyAsk),
			QString::fromLatin1(SystemOptions::kCollabAutoStandbyAlways),
			QString::fromLatin1(SystemOptions::kCollabAutoStandbyNever) },
		{ QStringLiteral("Спрашивать"), QStringLiteral("Всегда"),
			QStringLiteral("Никогда") },
		QString::fromLatin1(SystemOptions::kCollabAutoStandbyAsk));

	registerCollabOption(registry, SystemOptions::kCollabPresenceShow,
		QStringLiteral("Показывать мой курсор"),
		QStringLiteral("Передавать ли другим участникам мой курсор и выделение."),
		SystemOptionType::Boolean, true);

	registerCollabOption(registry, SystemOptions::kCollabPresenceShowObservers,
		QStringLiteral("Курсоры наблюдателей"),
		QStringLiteral("Показывать курсоры участников, у которых только чтение. "
			"По умолчанию включено."),
		SystemOptionType::Boolean, true);

	registerCollabIntOption(registry, SystemOptions::kCollabPresenceCursorHz,
		QStringLiteral("Частота курсора, Гц"),
		QStringLiteral("Сколько раз в секунду отправлять позицию курсора; "
			"10–15 обычно достаточно."),
		SystemOptions::kCollabPresenceCursorHzDefault,
		SystemOptions::kCollabPresenceCursorHzMinimum,
		SystemOptions::kCollabPresenceCursorHzMaximum);

	registerCollabOption(registry, SystemOptions::kCollabPresenceAoi,
		QStringLiteral("Фильтр по области видимости"),
		QStringLiteral("Пересылать курсоры только тем, кто видит эту область доски."),
		SystemOptionType::Boolean, true);

	registerCollabEnumOption(registry, SystemOptions::kCollabFanout,
		QStringLiteral("Топология рассылки"),
		QStringLiteral("Звезда — клиенты подключены к ведущему; "
			"дерево ретрансляторов — суперпиры (этап 5)."),
		{ QString::fromLatin1(SystemOptions::kCollabFanoutStar),
			QString::fromLatin1(SystemOptions::kCollabFanoutRelayTree) },
		{ QStringLiteral("Звезда"), QStringLiteral("Дерево ретрансляторов") },
		QString::fromLatin1(SystemOptions::kCollabFanoutStar));
}
