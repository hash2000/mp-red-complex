#include "Libs/CollabNet/collab_options.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_option.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_options_registry.h"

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
		QStringLiteral("Автообнаружение в локальной сети"),
		QStringLiteral("Объявлять этот узел маяком в LAN, чтобы его видели другие. "
			"Сам клиент с включённой GNS-сетью прослушивает чужие маяки и видит "
			"объявляющие себя узлы и при выключенном флаге."),
		SystemOptionType::Boolean, SystemOptions::kCollabDiscoveryDefault);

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
		QStringLiteral("Звезда — клиенты подключены к ведущему и позиционный AOI считается "
			"на ведущем. Дерево ретрансляторов (канал presence при числе участников не ниже "
			"collab.fanoutThreshold) снижает число копий с корня, но в v1 пересылает курсоры "
			"всем детям ветви с правом board.view без позиционного AOI на ретрансляторах."),
		{ QString::fromLatin1(SystemOptions::kCollabFanoutStar),
			QString::fromLatin1(SystemOptions::kCollabFanoutRelayTree) },
		{ QStringLiteral("Звезда"), QStringLiteral("Дерево ретрансляторов") },
		QString::fromLatin1(SystemOptions::kCollabFanoutStar));

	registerCollabOption(registry, SystemOptions::kCollabFanoutRelayAllowed,
		QStringLiteral("Разрешить мой узел как ретранслятор"),
		QStringLiteral("Согласие раздавать чужие курсоры через мой канал как суперпиру в режиме "
			"relay-tree. По умолчанию выключено — узел работает только листом дерева."),
		SystemOptionType::Boolean, SystemOptions::kCollabFanoutRelayAllowedDefault);

	registerCollabIntOption(registry, SystemOptions::kCollabFanoutWidth,
		QStringLiteral("Ширина ветви ретрансляции"),
		QStringLiteral("Целевое число детей на ретранслятор и верхняя граница числа ретрансляторов у корня."),
		SystemOptions::kCollabFanoutWidthDefault, 2, 32);

	registerCollabIntOption(registry, SystemOptions::kCollabFanoutThreshold,
		QStringLiteral("Порог включения дерева ретрансляции"),
		QStringLiteral("Минимальное число участников сервиса с правом просмотра, при котором "
			"режим relay-tree строит дерево (ниже порога используется звезда)."),
		SystemOptions::kCollabFanoutThresholdDefault, 3, 64);

	registerCollabEnumOption(registry, SystemOptions::kCollabNatMode,
		QStringLiteral("Доступ к серверу из-за NAT"),
		QStringLiteral("off — только локальная сеть/прямой адрес; auto — маппинг порта "
			"UPnP/NAT-PMP и P2P ICE через custom signaling. По умолчанию выключено."),
		{ QString::fromLatin1(SystemOptions::kCollabNatModeOff),
			QString::fromLatin1(SystemOptions::kCollabNatModeAuto) },
		{ QStringLiteral("Выключено"),
			QStringLiteral("Автоматически (UPnP / NAT-PMP + ICE)") },
		QString::fromLatin1(SystemOptions::kCollabNatModeOff));

	registerCollabOption(registry, SystemOptions::kCollabStunServers,
		QStringLiteral("STUN-серверы"),
		QStringLiteral("Список STUN-серверов host:port через запятую для ICE и определения "
			"внешнего ip:port (например stun:stun.l.google.com:19302). По умолчанию пусто — "
			"внешние STUN-запросы не выполняются."),
		SystemOptionType::Text, QString());

#if defined(REDCOMPLEX_WITH_GNS)
	const QString defaultTransport = QStringLiteral("gns");
#else
	const QString defaultTransport = QStringLiteral("tcp");
#endif
	registerCollabEnumOption(registry, SystemOptions::kCollabTransport,
		QStringLiteral("Транспорт сети"),
		QStringLiteral("gns — GNS P2P/ICE по умолчанию для desktop; tcp — исходящее подключение к серверу комнат TCP/TLS"),
		{ QStringLiteral("gns"), QStringLiteral("tcp") },
		{ QStringLiteral("GNS (P2P/ICE)"), QStringLiteral("TCP/TLS комната") },
		defaultTransport);

	registerCollabEnumOption(registry, SystemOptions::kCollabHandbackPolicy,
		QStringLiteral("Возврат владельца сервиса"),
		QStringLiteral("confirm — текущий ведущий подтверждает возврат через уведомление/команду "
			"(таймаут 30 с, отказ не меняет власть); always — подтверждать автоматически."),
		{ QStringLiteral("confirm"), QStringLiteral("always") },
		{ QStringLiteral("Подтверждать вручную"), QStringLiteral("Принимать всегда") },
		QStringLiteral("confirm"));

	registerCollabOption(registry, SystemOptions::kCollabExternalAddress,
		QStringLiteral("Внешний адрес вручную"),
		QStringLiteral("Внешний host:port или [IPv6]:port для подключения из интернета "
			"(при ручном пробросе порта, публичном IP или адресе, узнанном извне). "
			"Имеет приоритет над UPnP и STUN при копировании и в переменной nat.endpoint. "
			"Пусто — не задан."),
		SystemOptionType::Text, QString());

	registerCollabIntOption(registry, SystemOptions::kChatMediaMaxBytes,
		QStringLiteral("Квота медиа-хранилища, байт"),
		QStringLiteral("Общий предел базы медиа-кеша (тип collab_media, по умолчанию "
			"512 МиБ). При превышении удаляются самые давно не используемые файлы."),
		SystemOptions::kChatMediaMaxBytesDefault,
		SystemOptions::kChatMediaMaxBytesMinimum, 2147483647);

	registerCollabIntOption(registry, SystemOptions::kChatMediaCacheDays,
		QStringLiteral("Срок жизни медиа в кеше, дней"),
		QStringLiteral("Файлы медиа-хранилища, которые не открывались дольше этого "
			"срока, удаляются при очистке кеша (по умолчанию 30 дней)."),
		SystemOptions::kChatMediaCacheDaysDefault, 1, 3650);

	registerCollabIntOption(registry, SystemOptions::kChatAttachmentMaxBytes,
		QStringLiteral("Максимальный размер вложения, байт"),
		QStringLiteral("Предел размера одной картинки или видео, добавляемого в чат "
			"(по умолчанию 16 МиБ). Большие файлы отклоняются до сохранения."),
		SystemOptions::kChatAttachmentMaxBytesDefault,
		SystemOptions::kChatAttachmentMaxBytesMinimum,
		SystemOptions::kChatAttachmentMaxBytesMaximum);

	registerCollabIntOption(registry, SystemOptions::kChatHistoryMaxBytes,
		QStringLiteral("Квота истории чата, байт"),
		QStringLiteral("Целевая квота локальной истории сообщений вместе со "
			"связанными метаданными (по умолчанию 64 МиБ)."),
		SystemOptions::kChatHistoryMaxBytesDefault, 1048576, 2147483647);

	registerCollabOption(registry, SystemOptions::kChatMediaAutoDownload,
		QStringLiteral("Загружать недостающие медиа по сети"),
		QStringLiteral("Если картинки, видео или стикера нет в локальном кеше медиа, "
			"запрашивать его у участников комнаты при открытии сообщения."),
		SystemOptionType::Boolean, true);

	registerCollabOption(registry, SystemOptions::kChatMediaDbAlias,
		QStringLiteral("База медиа-хранилища (алиас)"),
		QStringLiteral("Имя базы типа collab_media из реестра баз (по умолчанию "
			"collab_media — база data/collab_media.db профиля)."),
		SystemOptionType::Text,
		QString::fromLatin1(SystemOptions::kChatMediaDbAliasDefault));
}
