#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/Engine/scripting/system_options/resources_system_options_persistence.h"
#include "Libs/DocumentsUI/scripting/widgets/widget_registry.h"
#include "Libs/DocumentsUI/ui/doc_tab_panel/document_tabs_order.h"
#include "Libs/DocumentsUI/ui/main_window.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_option.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_options_registry.h"
#include "Libs/BaseWidgets/editor/navigation/text_navigation.h"
#include "Libs/BaseWidgets/extensions/text_edit_extensions.h"

#include <QPointer>

namespace {

/// Встроенные системные параметры UI-слоя: оформление текстовых документов,
/// порядок вкладок и удаление в проводнике.
void registerApplicationSystemOptions(SystemOptionsRegistry& registry) {
	// Правило сортировки/группировки вкладок документов: допустимые значения
	// берутся из реестра правил, поэтому новое правило достаточно добавить
	// в DocumentTabsOrderRegistry — настройка и UI настроек обновятся сами.
	registerDocumentTabsOrderOption(registry);

	// Глобальные параметры текста документов: размер и семейство шрифта
	// применяются сразу ко всем открытым документам и при их создании.
	auto registerTextOption = [&registry](const char* name, const QString& title,
		const QString& description, SystemOptionType type, const QVariant& value) {
		SystemOption option;
		option.name = QString::fromLatin1(name);
		option.title = title;
		option.description = description;
		option.type = type;
		option.defaultValue = value;
		if (type == SystemOptionType::Integer) {
			option.minimum = 0;
		}
		registry.registerOption(option);
	};

	auto registerTextEnumOption = [&registry](const char* name, const QString& title,
		const QString& description, const QStringList& values,
		const QStringList& valueTitles, const QString& value) {
		SystemOption option;
		option.name = QString::fromLatin1(name);
		option.title = title;
		option.description = description;
		option.type = SystemOptionType::Enum;
		option.values = values;
		option.valueTitles = valueTitles;
		option.defaultValue = value;
		registry.registerOption(option);
	};

	registerTextOption(SystemOptions::kDocumentsTextBufferLimit,
		QStringLiteral("Предел буфера текста, МБ"),
		QStringLiteral("Сколько памяти отводится под изменённые страницы "
			"виртуального редактора больших файлов. При превышении страницы "
			"выгружаются во временный файл. 0 — без предела."),
		SystemOptionType::Integer, SystemOptions::kDocumentsTextBufferLimitDefaultMb);
	registerTextOption(SystemOptions::kDocumentsTextWordWrap,
		QStringLiteral("Перенос строк текста"),
		QStringLiteral("Переносить длинные строки в редакторе кода и в "
			"виртуальном редакторе больших файлов."),
		SystemOptionType::Boolean, false);
	registerTextOption(SystemOptions::kDocumentsTextReadingMode,
		QStringLiteral("Режим чтения текста"),
		QStringLiteral("Показывать текстовые документы колонкой с отступами "
			"и ограниченной шириной из темы."),
		SystemOptionType::Boolean, false);
	registerTextOption(SystemOptions::kDocumentsTextFolding,
		QStringLiteral("Сворачивать блоки текста"),
		QStringLiteral("Показывать кнопки сворачивания многострочных блоков "
			"в редакторе."),
		SystemOptionType::Boolean, true);
	registerTextOption(SystemOptions::kDocumentsTextNestedFolding,
		QStringLiteral("Показывать вложенные блоки"),
		QStringLiteral("Показывать кнопки у вложенных блоков отдельно, "
			"а не только у внешнего."),
		SystemOptionType::Boolean, true);
	registerTextOption(SystemOptions::kDocumentsTextEmbeddedFolding,
		QStringLiteral("Сворачивать CSS/JavaScript в HTML"),
		QStringLiteral("Искать блоки CSS и JavaScript внутри HTML и "
			"сворачивать их."),
		SystemOptionType::Boolean, true);
	registerTextOption(SystemOptions::kDocumentsTextBlockHighlight,
		QStringLiteral("Подсвечивать блок под курсором"),
		QStringLiteral("Подсвечивать весь блок, в котором стоит курсор "
			"(только при одном курсоре)."),
		SystemOptionType::Boolean, true);
	registerTextOption(SystemOptions::kDocumentsTextFontSize,
		QStringLiteral("Размер шрифта текста"),
		QStringLiteral("Размер шрифта текстовых документов в пунктах. "
			"0 — системный размер."),
		SystemOptionType::Integer, 0);
	registerTextOption(SystemOptions::kDocumentsTextFontFamily,
		QStringLiteral("Шрифт текста"),
		QStringLiteral("Семейство шрифта текстовых документов. "
			"Пустая строка — системный моноширинный шрифт."),
		SystemOptionType::Text, QString());
	registerTextOption(SystemOptions::kDocumentsTextEncoding,
		QStringLiteral("Кодировка текста"),
		QStringLiteral("Кодировка чтения и записи текстовых документов "
			"(имя кодека QTextCodec, например UTF-8 или Windows-1251)."),
		SystemOptionType::Text,
		QString::fromLatin1(SystemOptions::kDocumentsTextEncodingDefault));

	// Отступы: ширина табуляции и стратегии при наборе Tab и при сохранении.
	registerTextOption(SystemOptions::kDocumentsTextTabSpaces,
		QStringLiteral("Ширина отступа, символов"),
		QStringLiteral("Сколько пробелов ставится нажатием Tab и какому числу "
			"символов равна табуляция."),
		SystemOptionType::Integer, SystemOptions::kDocumentsTextTabSpacesDefault);
	registerTextEnumOption(SystemOptions::kDocumentsTextTabEdit,
		QStringLiteral("Tab при наборе"),
		QStringLiteral("Вставлять пробелы или символ табуляции при нажатии Tab."),
		Extensions::TextEdit::tabModeIds(), Extensions::TextEdit::tabModeTitles(),
		QString::fromLatin1(SystemOptions::kDocumentsTextTabModeSpaces));
	registerTextEnumOption(SystemOptions::kDocumentsTextTabSave,
		QStringLiteral("Табы при сохранении"),
		QStringLiteral("Как сохранять ведущие табуляции: пробелами "
			"(по ширине отступа) или как есть."),
		Extensions::TextEdit::tabModeIds(), Extensions::TextEdit::tabModeTitles(),
		QString::fromLatin1(SystemOptions::kDocumentsTextTabModeSpaces));

	// Стратегия перемещения по токенам (Ctrl+Left/Right): значения берутся
	// из реестра стратегий, поэтому новая стратегия сама появится в настройках.
	TextNavigationStrategyRegistry navigationStrategies;
	QStringList navigationIds;
	QStringList navigationTitles;
	for (auto* strategy : navigationStrategies.strategies()) {
		navigationIds << strategy->id();
		navigationTitles << strategy->title();
	}
	registerTextEnumOption(SystemOptions::kDocumentsTextNavigation,
		QStringLiteral("Перемещение по токенам"),
		QStringLiteral("Стратегия Ctrl+Left/Right: по словам или по другому "
			"правилу из реестра стратегий."),
		navigationIds, navigationTitles,
		QString::fromLatin1(SystemOptions::kDocumentsTextNavigationDefault));

	// Удаление в проводнике: по умолчанию файлы уходят в корзину, но это
	// можно переключить на удаление насовсем.
	registerTextEnumOption(SystemOptions::kExplorerDeleteMode,
		QStringLiteral("Удаление в проводнике"),
		QStringLiteral("Куда удалять элементы файлового проводника: в корзину "
			"(файл можно восстановить) или сразу с диска."),
		{ QString::fromLatin1(SystemOptions::kExplorerDeleteModeTrash),
			QString::fromLatin1(SystemOptions::kExplorerDeleteModePermanent) },
		{ QStringLiteral("В корзину"), QStringLiteral("Удалять насовсем") },
		QString::fromLatin1(SystemOptions::kExplorerDeleteModeTrash));
}

} // namespace

class DocumentsUiController::Private {
public:
	std::unique_ptr<WidgetRegistry> widgetRegistry;
	QPointer<MainWindow> mainWindow;
};

DocumentsUiController::DocumentsUiController(Resources* resources, QObject* parent)
	: CommandController(resources, parent)
	, d(std::make_unique<Private>()) {
	if (resources) {
		setSystemOptionsPersistence(
			std::make_shared<ResourcesSystemOptionsPersistence>(resources));
	}

	d->widgetRegistry = std::make_unique<WidgetRegistry>();
	if (auto* registry = systemOptions()) {
		registerApplicationSystemOptions(*registry);
	}
}

DocumentsUiController::~DocumentsUiController() = default;

WidgetRegistry* DocumentsUiController::widgets() const {
	return d->widgetRegistry.get();
}

MainWindow* DocumentsUiController::mainWindow() const {
	return d->mainWindow.data();
}

void DocumentsUiController::setMainWindow(MainWindow* window) {
	d->mainWindow = window;
}

DocumentsUiController* DocumentsUiController::from(CommandController* controller) {
	return qobject_cast<DocumentsUiController*>(controller);
}

DocumentsUiController* DocumentsUiController::from(const std::shared_ptr<CommandContext>& context) {
	return context ? from(context->commandController()) : nullptr;
}
