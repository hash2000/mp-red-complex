#pragma once
#include <QVariant>
#include <QString>
#include <QStringList>

#include <optional>

/// Имена системных параметров. Системный параметр — переменная глобального
/// контекста; описание параметра (подпись, тип, допустимые значения) хранит
/// SystemOptionsRegistry.
namespace SystemOptions {
/// Правило сортировки/группировки вкладок документов.
/// Значение — идентификатор правила из DocumentTabsOrderRegistry.
constexpr const char* kDocumentsTabsOrder = "documents.tabs.order";

/// Глобальные параметры текстовых документов (редактор кода и виртуальный
/// редактор больших файлов). Значения по умолчанию применяются при создании
/// документа; документ может изменить их у себя, не трогая глобальные.
/// Предел буфера виртуального редактора в мегабайтах (0 — без предела).
constexpr const char* kDocumentsTextBufferLimit = "documents.text.buffer.limit";
constexpr int kDocumentsTextBufferLimitDefaultMb = 32;
/// Перенос длинных строк.
constexpr const char* kDocumentsTextWordWrap = "documents.text.wordwrap";
/// Режим чтения: отступы и ограниченная ширина колонки.
constexpr const char* kDocumentsTextReadingMode = "documents.text.reading";
/// Сворачивать блоки языка, показывать вложенные блоки и встроенные CSS/JS.
constexpr const char* kDocumentsTextFolding = "documents.text.folding";
constexpr const char* kDocumentsTextNestedFolding = "documents.text.folding.nested";
constexpr const char* kDocumentsTextEmbeddedFolding = "documents.text.folding.embedded";
/// Подсвечивать блок под единственным курсором.
constexpr const char* kDocumentsTextBlockHighlight = "documents.text.block.highlight";
/// Размер шрифта в пунктах (0 — системный).
constexpr const char* kDocumentsTextFontSize = "documents.text.font.size";
/// Семейство шрифта (пустая строка — системный моноширинный).
constexpr const char* kDocumentsTextFontFamily = "documents.text.font.family";
/// Кодировка чтения и записи файла (имя кодека QTextCodec).
constexpr const char* kDocumentsTextEncoding = "documents.text.encoding";
constexpr const char* kDocumentsTextEncodingDefault = "UTF-8";
/// Размер отступа при нажатии Tab и ширина табуляции в символах.
constexpr const char* kDocumentsTextTabSpaces = "documents.text.tab.spaces";
constexpr int kDocumentsTextTabSpacesDefault = 2;
/// Стратегия Tab при наборе: spaces — пробелы, tabs — символ '\t'.
constexpr const char* kDocumentsTextTabEdit = "documents.text.tab.edit";
/// Стратегия сохранения ведущих табов: spaces — пробелы, tabs — как есть.
constexpr const char* kDocumentsTextTabSave = "documents.text.tab.save";
constexpr const char* kDocumentsTextTabModeSpaces = "spaces";
constexpr const char* kDocumentsTextTabModeTabs = "tabs";
/// Стратегия перемещения по токенам (Ctrl+Left/Right): идентификатор из
/// TextNavigationStrategyRegistry.
constexpr const char* kDocumentsTextNavigation = "documents.text.navigation";
constexpr const char* kDocumentsTextNavigationDefault = "words";

/// Куда удалять элементы файлового проводника: в корзину или насовсем.
constexpr const char* kExplorerDeleteMode = "explorer.delete.mode";
constexpr const char* kExplorerDeleteModeTrash = "trash";
constexpr const char* kExplorerDeleteModePermanent = "permanent";

/// Параметры совместной работы (CollabModule).
constexpr const char* kCollabEnabled = "collab.enabled";
constexpr const char* kCollabListenPort = "collab.listenPort";
constexpr int kCollabListenPortDefault = 0;
constexpr const char* kCollabDiscovery = "collab.discovery";
constexpr bool kCollabDiscoveryDefault = false;
constexpr const char* kCollabMaxPeers = "collab.maxPeers";
constexpr int kCollabMaxPeersDefault = 16;
constexpr int kCollabMaxPeersMinimum = 2;
constexpr int kCollabMaxPeersMaximum = 64;
constexpr const char* kCollabDefaultNamePattern = "collab.defaultNamePattern";
constexpr const char* kCollabDefaultNamePatternDefault = "{user} · {document}";
constexpr const char* kCollabAutoStandby = "collab.autoStandby";
constexpr const char* kCollabAutoStandbyAsk = "ask";
constexpr const char* kCollabAutoStandbyAlways = "always";
constexpr const char* kCollabAutoStandbyNever = "never";
constexpr const char* kCollabPresenceShow = "collab.presence.show";
constexpr const char* kCollabPresenceShowObservers = "collab.presence.showObservers";
constexpr const char* kCollabPresenceCursorHz = "collab.presence.cursorHz";
constexpr int kCollabPresenceCursorHzDefault = 12;
constexpr int kCollabPresenceCursorHzMinimum = 5;
constexpr int kCollabPresenceCursorHzMaximum = 30;
constexpr const char* kCollabPresenceAoi = "collab.presence.aoi";
constexpr const char* kCollabFanout = "collab.fanout";
constexpr const char* kCollabFanoutStar = "star";
constexpr const char* kCollabFanoutRelayTree = "relay-tree";
constexpr const char* kCollabFanoutRelayAllowed = "collab.fanoutRelayAllowed";
constexpr bool kCollabFanoutRelayAllowedDefault = false;
constexpr const char* kCollabFanoutWidth = "collab.fanoutWidth";
constexpr int kCollabFanoutWidthDefault = 8;
constexpr const char* kCollabFanoutThreshold = "collab.fanoutThreshold";
constexpr int kCollabFanoutThresholdDefault = 16;
constexpr const char* kCollabNatMode = "collab.natMode";
constexpr const char* kCollabNatModeOff = "off";
constexpr const char* kCollabNatModeAuto = "auto";
constexpr const char* kCollabStunServers = "collab.stunServers";
constexpr const char* kCollabTransport = "collab.transport";
constexpr const char* kCollabExternalAddress = "collab.externalAddress";
constexpr const char* kCollabHandbackPolicy = "collab.handbackPolicy";

/// Квоты и настройки медиа-хранилища чата (тип базы collab_media).
constexpr const char* kChatHistoryMaxBytes = "chat.history.maxBytes";
constexpr int kChatHistoryMaxBytesDefault = 64 * 1024 * 1024;
constexpr const char* kChatMediaMaxBytes = "chat.media.maxBytes";
constexpr int kChatMediaMaxBytesDefault = 512 * 1024 * 1024;
constexpr int kChatMediaMaxBytesMinimum = 16 * 1024 * 1024;
constexpr const char* kChatMediaCacheDays = "chat.media.cacheDays";
constexpr int kChatMediaCacheDaysDefault = 30;
constexpr const char* kChatAttachmentMaxBytes = "chat.attachment.maxBytes";
constexpr int kChatAttachmentMaxBytesDefault = 16 * 1024 * 1024;
constexpr int kChatAttachmentMaxBytesMinimum = 64 * 1024;
constexpr int kChatAttachmentMaxBytesMaximum = 512 * 1024 * 1024;
constexpr const char* kChatMediaAutoDownload = "chat.media.autoDownload";
constexpr const char* kChatMediaDbAlias = "chat.media.dbAlias";
constexpr const char* kChatMediaDbAliasDefault = "collab_media";
} // namespace SystemOptions

/// Тип значения системного параметра: по нему выбирается редактор в UI.
enum class SystemOptionType {
	Text,
	Boolean,
	Integer,
	Color,
	Enum,
};

/// Описание системного параметра.
struct SystemOption {
	QString name;               ///< имя переменной глобального контекста
	QString title;              ///< подпись в интерфейсе настроек
	QString description;        ///< пояснение (tooltip)
	SystemOptionType type = SystemOptionType::Text;
	QVariant defaultValue;      ///< значение по умолчанию
	QStringList values;         ///< идентификаторы значений для Enum
	QStringList valueTitles;    ///< подписи значений для Enum (параллельно values)
	/// Границы для Integer; пусто — без ограничения с этой стороны.
	std::optional<int> minimum;
	std::optional<int> maximum;

	/// Значение с учётом границ; для не-Integer не используется.
	int clampInt(int value) const;
};
