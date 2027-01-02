#include "Content/DirectoryExplorerModule/documents/dual_explorer_document.h"
#include "Content/DirectoryExplorerModule/documents/dual_explorer_document/transfer_dialog.h"
#include "Content/DirectoryExplorerModule/services/directory_explorer_service.h"
#include "Content/DirectoryExplorerModule/services/directory_search_operation.h"
#include "Content/DirectoryExplorerModule/services/directory_operation.h"
#include "Content/DirectoryExplorerModule/widgets/bread_crumbs_tree.h"
#include "Content/DirectoryExplorerModule/widgets/dual_explorer_panel.h"
#include "Content/DirectoryExplorerModule/widgets/explorer_columns_editor.h"
#include "Libs/BaseWidgets/editor/widgets/search_bar.h"
#include "Libs/Base/background_task_registry.h"
#include "Libs/BaseWidgets/ribbon/document_ribbon.h"
#include "Libs/BaseWidgets/ribbon/ribbon_button.h"
#include "Libs/BaseWidgets/properties/properties_list_widget.h"
#include "Libs/BaseWidgets/tree_view/drill_down/drill_down_tree.h"
#include "Libs/BaseWidgets/tree_view/drill_down/i_drill_down_tree_data_provider.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_option.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/DocumentsUI/ui/main_window.h"

#include <QAction>
#include <QClipboard>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QPointer>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QShortcut>
#include <QSplitter>
#include <QThread>
#include <QToolButton>
#include <QUuid>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace {

/// Стандартные имена переменных документа: через точку, с маленькой буквы.
/// `location` — каталог активной панели (он же подсказка вкладки), у двойного
/// проводника есть ещё адреса панелей.
const QString kLocation = QStringLiteral("location");
/// Стандартная переменная заголовка вкладки (см. DocumentWidget).
const QString kTitle = QStringLiteral("title");
const QString kLeftLocation = QStringLiteral("location.left");
const QString kRightLocation = QStringLiteral("location.right");
const QString kActivePanel = QStringLiteral("panel.active");
const QString kColumns = QStringLiteral("columns");
const QString kPanelAliases = QStringLiteral("panel.aliases");
const QString kPanelAlias = QStringLiteral("panel.alias");
const QString kHistoryDepth = QStringLiteral("history.depth");
/// Второе имя `location`: документ находится и по `path`.
const QString kPathAlias = QStringLiteral("path");
/// Собственный mime-тип «вырезано»: список локальных путей UTF-8 через
/// перевод строки. Буфер без него — обычное копирование (в том числе из
/// другого приложения).
const QString kCutFilesMimeType = QStringLiteral("application/x-mp-cut-files");

/// Имя шаблона поиска для переменных контекста.
QString searchPatternName(DirectorySearchPattern pattern) {
	switch (pattern) {
	case DirectorySearchPattern::Regex:
		return QStringLiteral("regex");
	case DirectorySearchPattern::Simplified:
		return QStringLiteral("simplified");
	case DirectorySearchPattern::Plain:
		break;
	}

	return QStringLiteral("plain");
}

/// Подпись шаблона в панели свойств (совпадает с вариантами комбо).
QString searchPatternLabel(DirectorySearchPattern pattern) {
	const auto translate = [](const char* text) {
		return QCoreApplication::translate("DirectoryExplorerDocument", text);
	};
	switch (pattern) {
	case DirectorySearchPattern::Regex:
		return translate("Regex");
	case DirectorySearchPattern::Simplified:
		return translate("Упрощённый");
	case DirectorySearchPattern::Plain:
		break;
	}

	return translate("Текст");
}

DirectorySearchPattern searchPatternFromLabel(const QString& label) {
	if (label == searchPatternLabel(DirectorySearchPattern::Regex)) {
		return DirectorySearchPattern::Regex;
	}
	if (label == searchPatternLabel(DirectorySearchPattern::Simplified)) {
		return DirectorySearchPattern::Simplified;
	}

	return DirectorySearchPattern::Plain;
}

/// Обратное преобразование имени шаблона из переменной контекста.
DirectorySearchPattern searchPatternFromName(const QString& name) {
	if (name == QLatin1String("regex")) {
		return DirectorySearchPattern::Regex;
	}
	if (name == QLatin1String("simplified")) {
		return DirectorySearchPattern::Simplified;
	}

	return DirectorySearchPattern::Plain;
}

QList<DrillDownColumn> defaultExplorerColumns() {
	const auto text = [](const char* value) {
		return QCoreApplication::translate("DirectoryExplorerDocument", value);
	};
	return {
		{ text("Имя"), QString(), Qt::AlignLeft | Qt::AlignVCenter,
			QStringLiteral("name"), true, true },
		{ QStringLiteral("#"), DrillDownNodeProperty::index(),
			Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("index"), true, false },
		{ text("Размер"), DrillDownNodeProperty::sizeText(),
			Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("size"), true, false },
		{ text("Изменён"), DrillDownNodeProperty::modifiedText(),
			Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("modified"), true, false },
		{ text("Тип"), DrillDownNodeProperty::type(),
			Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("type"), true, false },
		{ text("Атрибуты"), DrillDownNodeProperty::attributes(),
			Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("attributes"), true, false },
	};
}

QString columnsToJson(const QList<DrillDownColumn>& columns) {
	QJsonArray array;
	for (const auto& column : columns) {
		QJsonObject object;
		object.insert(QStringLiteral("alias"), column.alias);
		object.insert(QStringLiteral("title"), column.title);
		object.insert(QStringLiteral("visible"), column.visible);
		array.append(object);
	}

	return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

QList<DrillDownColumn> columnsFromJson(const QString& text,
	const QList<DrillDownColumn>& defaults) {
	auto result = defaults;
	const auto document = QJsonDocument::fromJson(text.toUtf8());
	if (!document.isArray()) {
		return result;
	}

	QList<DrillDownColumn> ordered;
	for (const auto& value : document.array()) {
		const auto object = value.toObject();
		const auto alias = object.value(QStringLiteral("alias")).toString();
		for (const auto& column : result) {
			if (column.alias != alias) {
				continue;
			}

			auto copy = column;
			copy.visible = column.mandatory
				? true : object.value(QStringLiteral("visible")).toBool(true);
			if (std::none_of(ordered.cbegin(), ordered.cend(),
				[&alias](const DrillDownColumn& present) {
					return present.alias == alias;
				})) {
				ordered.append(copy);
			}
			break;
		}
	}

	for (const auto& column : result) {
		const bool present = std::any_of(ordered.cbegin(), ordered.cend(),
			[&column](const DrillDownColumn& value) {
				return value.alias == column.alias;
			});
		if (!present) {
			ordered.append(column);
		}
	}

	return ordered;
}

/// Защита от повторного входа при переносе состояния контекста в интерфейс.
class ContextGuard {
public:
	explicit ContextGuard(bool& flag)
		: _flag(flag) {
		_flag = true;
	}

	~ContextGuard() {
		_flag = false;
	}

private:
	bool& _flag;
};

bool isDirectoryNode(const TreeNodePtr& node) {
	return node && node->properties().value(QStringLiteral("isDir")).toBool();
}

QString describeNodes(const QList<TreeNodePtr>& nodes) {
	QStringList names;
	for (const auto& node : nodes) {
		names.append(node->name());
	}

	const int limit = 5;
	if (names.size() > limit) {
		names = names.mid(0, limit);
		names.append(QStringLiteral("…"));
	}

	return names.join(QStringLiteral(", "));
}

QList<QUrl> localClipboardUrls() {
	QList<QUrl> result;
	auto* clipboard = QGuiApplication::clipboard();
	const auto* mime = clipboard ? clipboard->mimeData() : nullptr;
	if (!mime || !mime->hasUrls()) {
		return result;
	}

	for (const auto& url : mime->urls()) {
		if (url.isLocalFile()) {
			result.append(url);
		}
	}

	return result;
}

/// Файл запускается системой: расширение, которое Windows считает
/// исполняемым, либо бит выполнения у файла.
bool isLaunchableFile(const QString& path) {
	const QFileInfo info(path);
	if (!info.exists() || !info.isFile()) {
		return false;
	}

	const auto suffix = info.suffix().toLower();
	if (QStringList{ QStringLiteral("exe"), QStringLiteral("com"),
		QStringLiteral("bat"), QStringLiteral("cmd"), QStringLiteral("msi"),
		QStringLiteral("lnk") }.contains(suffix)) {
		return true;
	}

	return info.isExecutable();
}

/// Архив, который панель умеет показывать своим содержимым.
bool isArchiveFile(const QString& path) {
	const auto suffix = QFileInfo(path).suffix().toLower();
	return QStringList{ QStringLiteral("zip") }.contains(suffix);
}

} // namespace

struct DualExplorerDocument::Private {
	DualExplorerDocument* q = nullptr;
	DirectoryExplorerService* service = nullptr;
	DualExplorerPanel* panels[2] = { nullptr, nullptr };
	int panelCount = 2;
	int active = 0;
	DocumentRibbon* ribbon = nullptr;
	ExplorerColumnsEditor* columnsEditor = nullptr;
	SearchBar* searchBar = nullptr;
	/// Режим открытой строки поиска. Строка одна на документ, поэтому
	/// одновременно открыт ровно один режим: поиск или подсветка.
	SearchMode searchMode = SearchMode::None;
	/// Параметры поиска и подсветки независимы: строка запроса живёт в
	/// строке поиска, остальное — в группах «Параметры поиска» и
	/// «Параметры подсветки» панели свойств.
	DirectorySearchQuery searchQuery;
	DirectorySearchQuery highlightQuery;
	/// Фоновый поиск: один на документ, новый запуск отменяет прежний.
	DirectorySearchOperation* searchOperation = nullptr;
	struct RunningSearch {
		SearchMode mode = SearchMode::None;
		DirectorySearchAddress address;
	};
	std::optional<RunningSearch> runningSearch;
	RibbonButton* searchButton = nullptr;
	RibbonButton* highlightButton = nullptr;
	/// Текущая операция над файлами (одна на документ).
	QPointer<DirectoryOperation> operation;
	QList<DrillDownColumn> columns;
	int historyDepth = 50;
	RibbonButton* backButton = nullptr;
	RibbonButton* forwardButton = nullptr;
	bool applyingContext = false;
	/// Заголовок, который документ выставил сам (по каталогу активной панели):
	/// по нему видно, задал ли контекст `title` явно.
	QString derivedTitle;
	/// Заголовок задан извне (командой): производный его не перекрывает.
	bool titlePinned = false;

	DualExplorerPanel* panel(int index) const {
		return index >= 0 && index < panelCount ? panels[index] : nullptr;
	}
};

DualExplorerDocument::DualExplorerDocument(DirectoryExplorerService* service,
	QWidget* parent)
	: DualExplorerDocument(service, 2, parent) {
}

DualExplorerDocument::DualExplorerDocument(DirectoryExplorerService* service,
	int panels, QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	d->service = service;
	d->panelCount = qBound(1, panels, 2);
	d->columns = defaultExplorerColumns();

	setGlyph(QStringLiteral("🗂"));
	setTitle(tr("Проводник"));
	d->derivedTitle = title();

	auto* splitter = new QSplitter(Qt::Horizontal, this);
	splitter->setObjectName(QStringLiteral("DualExplorerSplitter"));
	splitter->setChildrenCollapsible(false);

	for (int index = 0; index < d->panelCount; index++) {
		d->panels[index] = new DualExplorerPanel(service, splitter);
		d->panels[index]->setProperty("panelSide", index == 0
			? QStringLiteral("left") : QStringLiteral("right"));
		d->panels[index]->setAccessibleName(d->panelCount == 1
			? tr("Панель") : (index == 0 ? tr("Левая панель") : tr("Правая панель")));
		d->panels[index]->setAlias(d->panelCount == 1
			? QStringLiteral("main")
			: (index == 0 ? QStringLiteral("left") : QStringLiteral("right")));
		d->panels[index]->setColumns(visibleColumns());
		splitter->addWidget(d->panels[index]);
		splitter->setStretchFactor(index, 1);
	}

	d->ribbon = new DocumentRibbon(this);
	createRibbon();
	createShortcuts();

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	layout->addWidget(d->ribbon, 0);
	layout->addWidget(splitter, 1);

	// Строка поиска — под панелями, как в остальных документах: поле
	// запроса, счётчик, значок параметров и закрытие. Остальные параметры
	// поиска живут в панели свойств (группа «Поиск»).
	d->searchBar = new SearchBar(this);
	d->searchBar->setNavigationVisible(false);
	d->searchBar->setPlaceholder(tr("Найти файлы и папки"));
	d->searchBar->hide();
	layout->addWidget(d->searchBar, 0);

	connect(d->searchBar, &SearchBar::queryChanged, this, [this] { applySearch(); });
	connect(d->searchBar, &SearchBar::closeRequested, this,
		[this] { closeSearch(); });
	connect(d->searchBar, &SearchBar::settingsRequested, this,
		[this] { openSearchSettings(); });

	for (int index = 0; index < d->panelCount; index++) {
		auto* panel = d->panels[index];
		connect(panel, &DualExplorerPanel::activeRequested, this,
			[this, index] { setActivePanel(index, false); });
		connect(panel, &DualExplorerPanel::addressChanged, this,
			[this](const DirectoryAddress&) {
				updateContextVariables();
				// Без контекста updateContextVariables ничего не делает, а
				// заголовок по каталогу нужен и такому документу.
				updateTitleFromActivePanel();
				emit propertiesChanged();
			});
		connect(panel, &DualExplorerPanel::nodeActivated, this,
			[this](const TreeNodePtr& node) { openNode(node); });
		connect(panel, &DualExplorerPanel::nodeContextMenuRequested, this,
			[this, index](const TreeNodePtr& node, const QPoint& globalPos) {
				setActivePanel(index, false);
				showNodeContextMenu(node, globalPos);
			});
		connect(panel, &DualExplorerPanel::emptyAreaContextMenuRequested, this,
			[this, index](const QPoint& globalPos) {
				setActivePanel(index, false);
				showEmptyAreaContextMenu(globalPos);
			});
		connect(panel, &DualExplorerPanel::errorOccurred, this,
			[this](const QString& message) { logError(message); });
		connect(panel, &DualExplorerPanel::selectionChanged, this,
			[this] { emit propertiesChanged(); });
		connect(panel, &DualExplorerPanel::historyChanged, this, [this] {
			updateHistoryButtons();
			emit propertiesChanged();
		});
		connect(panel, &DualExplorerPanel::panelSwitchRequested, this,
			[this](bool) { switchPanel(); });
		// Поиск, введённый адресом `search://...`: параметры строки поиска
		// приводятся к состоянию из адреса.
		connect(panel, &DualExplorerPanel::searchCleared, this, [this] {
			updateSearchContext();
			updateContextVariables();
			updateHistoryButtons();
			if (d->searchBar) {
				d->searchBar->setCount(0);
			}
			emit propertiesChanged();
		});
		connect(panel, &DualExplorerPanel::searchAddressRequested, this,
			[this](const DirectoryAddress& root) {
				DirectorySearchAddress search;
				search.root = root;
				// Адрес `search://...` — это поиск: берём параметры поиска,
				// а не подсветки, даже если сейчас открыт режим подсветки.
				search.query = d->searchQuery;
				if (d->searchBar) {
					search.query.text = d->searchBar->input()->text();
				}
				applySearchAddress(search);
			});
		connect(panel, &DualExplorerPanel::searchAddressParsed, this,
			[this](const DirectorySearchAddress& search) {
				applySearchAddress(search);
			});
		connect(panel, &DualExplorerPanel::searchRestoreRequested, this,
			[this](const DirectorySearchAddress& search) {
				applySearchAddress(search);
			});
		connect(panel, &DualExplorerPanel::searchApplied, this,
			[this, panel](const DirectorySearchAddress& search) {
				setSearchParameters(search.query, SearchMode::Search);
				if (!d->searchBar->isVisible()) {
					d->searchBar->show();
				}
				d->searchBar->setCount(panel->tree()->model()
					? panel->tree()->model()->rowCount() : 0);
				updateSearchContext();
				updateContextVariables();
				updateHistoryButtons();
				emit propertiesChanged();
			});
	}

	setActivePanel(0, false);

	if (d->service) {
		const auto home = d->service->home();
		for (int index = 0; index < d->panelCount; index++) {
			d->panels[index]->setHistoryDepth(d->historyDepth);
			d->panels[index]->navigateTo(home);
		}
	}
	updateHistoryButtons();
	// Заголовок вкладки — каталог активной панели: он выставляется сразу,
	// не дожидаясь привязки контекста.
	updateTitleFromActivePanel();

	// Tab должен переключать панели из любой точки документа, в том числе
	// когда фокус находится на кнопке ленты или в адресной строке.
	if (auto* application = QCoreApplication::instance()) {
		application->installEventFilter(this);
	}
}

DualExplorerDocument::~DualExplorerDocument() {
	if (auto* application = QCoreApplication::instance()) {
		application->removeEventFilter(this);
	}
}

void DualExplorerDocument::createRibbon() {
	auto* navigationGroup = d->ribbon->addGroup(tr("Навигация"));
	auto* actionsGroup = d->ribbon->addGroup(tr("Действия"));

	auto addAction = [this](QHBoxLayout* group, const QString& label,
		const QString& tooltip, const std::function<void()>& action) {
		auto* button = d->ribbon->addButton(group, label, tooltip);
		if (button) {
			connect(button, &RibbonButton::clicked, this, action);
		}
		return button;
	};

	d->backButton = addAction(navigationGroup, QStringLiteral("←"),
		tr("Назад по истории (Alt+Left)"),
		[this] { if (auto* panel = activePanel()) { panel->goBack(); } });
	d->forwardButton = addAction(navigationGroup, QStringLiteral("→"),
		tr("Вперёд по истории (Alt+Right)"),
		[this] { if (auto* panel = activePanel()) { panel->goForward(); } });
	addAction(navigationGroup, QStringLiteral("⟳"),
		tr("Обновить — перечитать текущий каталог (Ctrl+R)"),
		[this] { if (auto* panel = activePanel()) { panel->refresh(); } });
	addAction(navigationGroup, QStringLiteral("↑"),
		tr("Вверх — подняться на уровень выше (Backspace)"),
		[this] { goUp(); });
	addAction(navigationGroup, QStringLiteral("⌂"),
		tr("Домой — перейти в домашний каталог"),
		[this] { goHome(); });
	addAction(navigationGroup, QStringLiteral("⌖"),
		tr("Адрес — изменить адрес вручную (Ctrl+L, F4)"),
		[this] { focusAddress(); });
	if (d->panelCount > 1) {
		addAction(navigationGroup, QStringLiteral("⇄"),
			tr("Панель — переключить активную панель (Tab)"),
			[this] { switchPanel(); });
	}

	addAction(actionsGroup, QStringLiteral("✎"),
		tr("Редактировать — открыть файл в редакторе (F3)"),
		[this] { editCurrent(); });
	addAction(actionsGroup, QStringLiteral("📁"),
		tr("Новая папка — создать каталог (F7)"),
		[this] { makeDirectory(); });
	addAction(actionsGroup, QStringLiteral("🏷"),
		tr("Переименовать — переименовать элемент (F2)"),
		[this] { renameCurrent(); });
	addAction(actionsGroup, QStringLiteral("🗑"),
		tr("Удалить — удалить выбранные элементы (F8)"),
		[this] { removeSelection(); });
	addAction(actionsGroup, QStringLiteral("⧉"),
		tr("Копировать — скопировать в буфер обмена (Shift+F5)"),
		[this] { copyToSystemClipboard(); });
	addAction(actionsGroup, QStringLiteral("✂"),
		tr("Вырезать — вырезать выбранные файлы в буфер обмена (Ctrl+X)"),
		[this] { cutToSystemClipboard(); });
	addAction(actionsGroup, QStringLiteral("📋"),
		tr("Вставить — вставить из буфера обмена"),
		[this] { pasteFromSystemClipboard(); });

	// Поиск и подсветка — два независимых действия в группе «Поиск».
	// У каждой кнопки есть маленький значок свойств: он открывает свою
	// группу («Параметры поиска» или «Параметры подсветки»), а большая
	// часть кнопки — общую строку поиска в нужном режиме.
	auto* searchGroup = d->ribbon->addGroup(tr("Поиск"));
	d->searchButton = d->ribbon->addButton(searchGroup, QStringLiteral("🔍"),
		tr("Поиск файлов и папок — заполнить панель найденным (Ctrl+F)"),
		QStringLiteral("search"));
	d->highlightButton = d->ribbon->addButton(searchGroup, QStringLiteral("🖍"),
		tr("Подсветка файлов и папок — пометить найденное на текущем уровне "
			"(Alt+символ)"), QStringLiteral("highlight"));

	const auto bindSearchButton = [this](RibbonButton* button, SearchMode mode) {
		if (!button) {
			return;
		}

		button->setCheckable(true);
		connect(button, &RibbonButton::toggled, this, [this, mode](bool checked) {
			setSearchMode(mode, checked);
		});
	};
	bindSearchButton(d->searchButton, SearchMode::Search);
	bindSearchButton(d->highlightButton, SearchMode::Highlight);

	// «Панели» — последняя группа ленты: обмен адресами и операции между
	// панелями. У однопанельного документа группы нет.
	if (d->panelCount > 1) {
		auto* panelsGroup = d->ribbon->addGroup(tr("Панели"));
		addAction(panelsGroup, QStringLiteral("↦"),
			tr("Переместить в другую панель (F6)"),
			[this] { moveSelection(); });
		addAction(panelsGroup, QStringLiteral("⇉"),
			tr("Копировать в другую панель (F5)"),
			[this] { copySelection(); });
		addAction(panelsGroup, QStringLiteral("⇢"),
			tr("Копировать адрес в другую панель — открыть адрес активной "
				"панели в неактивной"),
			[this] { copyAddressToOtherPanel(); });
		addAction(panelsGroup, QStringLiteral("⇋"),
			tr("Поменять местами — обменять адреса панелей"),
			[this] { swapPanelAddresses(); });
	}

	connect(d->ribbon, &DocumentRibbon::propertiesRequested, this,
		[this](const QString& groupId) { showProperties(groupId); });
}

void DualExplorerDocument::createShortcuts() {
	auto add = [this](const QString& key, const std::function<void()>& action) {
		auto* shortcut = new QShortcut(QKeySequence(key), this);
		shortcut->setContext(Qt::WidgetWithChildrenShortcut);
		connect(shortcut, &QShortcut::activated, this, action);
	};

	add(QStringLiteral("F2"), [this] { renameCurrent(); });
	add(QStringLiteral("F3"), [this] { editCurrent(); });
	// F4 — режим редактирования адреса (как в файловых менеджерах),
	// правка файла остаётся на F3.
	add(QStringLiteral("F4"), [this] { focusAddress(); });
	add(QStringLiteral("Ctrl+F"), [this] { showSearch(); });
	add(QStringLiteral("Shift+F5"), [this] { copyToSystemClipboard(); });
	add(QStringLiteral("Ctrl+X"), [this] { cutToSystemClipboard(); });
	// F5 — копирование в другую панель: так же поступает Total Commander.
	add(QStringLiteral("F5"), [this] { copySelection(); });
	add(QStringLiteral("F6"), [this] { moveSelection(); });
	add(QStringLiteral("F7"), [this] { makeDirectory(); });
	add(QStringLiteral("F8"), [this] { removeSelection(); });
	add(QStringLiteral("Ctrl+R"), [this] { if (auto* panel = activePanel()) { panel->refresh(); } });
	add(QStringLiteral("Ctrl+H"), [this] { toggleHidden(); });
	add(QStringLiteral("Ctrl+L"), [this] { focusAddress(); });
	add(QStringLiteral("Alt+Left"), [this] {
		if (auto* panel = activePanel()) {
			panel->goBack();
		}
	});
	add(QStringLiteral("Alt+Right"), [this] {
		if (auto* panel = activePanel()) {
			panel->goForward();
		}
	});
}

DualExplorerPanel* DualExplorerDocument::leftPanel() const {
	return d->panels[0];
}

DualExplorerPanel* DualExplorerDocument::rightPanel() const {
	return d->panel(1);
}

DualExplorerPanel* DualExplorerDocument::panel(int index) const {
	return d->panel(index);
}

DualExplorerPanel* DualExplorerDocument::activePanel() const {
	return d->panel(d->active);
}

int DualExplorerDocument::activePanelIndex() const {
	return d->active;
}

int DualExplorerDocument::panelCount() const {
	return d->panelCount;
}

void DualExplorerDocument::setActivePanel(int index, bool focus) {
	if (!d->panel(index)) {
		return;
	}

	const bool changed = d->active != index;
	d->active = index;

	for (int panelIndex = 0; panelIndex < d->panelCount; panelIndex++) {
		if (d->panels[panelIndex]) {
			d->panels[panelIndex]->setActive(panelIndex == d->active);
		}
	}

	if (focus && activePanel()) {
		activePanel()->focusTree();
	}

	updateContextVariables();
	updateHistoryButtons();
	// Заголовок вкладки следует за активной панелью и без контекста.
	updateTitleFromActivePanel();
	if (changed) {
		emit activePanelChanged(d->active);
	}
	emit propertiesChanged();
}

bool DualExplorerDocument::navigate(int index, const QString& address) {
	auto* target = d->panel(index);
	if (!target) {
		return false;
	}

	return target->navigateTo(address);
}

void DualExplorerDocument::switchPanel() {
	if (d->panelCount < 2) {
		return;
	}

	setActivePanel(d->active == 0 ? 1 : 0, true);
}

void DualExplorerDocument::goUp() {
	auto* panel = activePanel();
	if (!panel) {
		return;
	}

	if (!panel->goUp()) {
		logInfo(tr("Выше подниматься некуда"));
	}
}

void DualExplorerDocument::goHome() {
	if (auto* panel = activePanel()) {
		panel->goHome();
	}
}

void DualExplorerDocument::focusAddress() {
	if (auto* panel = activePanel()) {
		panel->startAddressEditing();
	}
}

void DualExplorerDocument::toggleHidden() {
	auto* panel = activePanel();
	if (!panel) {
		return;
	}

	panel->setShowHidden(!panel->showHidden());
	emit propertiesChanged();
}

void DualExplorerDocument::updateHistoryButtons() {
	const auto* panel = activePanel();
	if (d->backButton) {
		d->backButton->setEnabled(panel && panel->canGoBack());
	}
	if (d->forwardButton) {
		d->forwardButton->setEnabled(panel && panel->canGoForward());
	}
}

void DualExplorerDocument::setHistoryDepth(int depth) {
	const int bounded = qBound(1, depth, 1000);
	if (d->historyDepth == bounded) {
		return;
	}

	d->historyDepth = bounded;
	for (int index = 0; index < d->panelCount; index++) {
		if (d->panels[index]) {
			d->panels[index]->setHistoryDepth(bounded);
		}
	}

	updateHistoryButtons();
	updateContextVariables();
}

QList<DrillDownColumn> DualExplorerDocument::visibleColumns() const {
	QList<DrillDownColumn> result;
	for (auto column : d->columns) {
		if (column.mandatory) {
			column.visible = true;
		}
		if (column.visible) {
			result.append(column);
		}
	}

	return result;
}

QString DualExplorerDocument::columnsJson() const {
	return columnsToJson(d->columns);
}

void DualExplorerDocument::applyColumns(const QList<DrillDownColumn>& columns,
	bool updateEditor) {
	if (columns.isEmpty()) {
		return;
	}

	d->columns = columns;
	for (auto& column : d->columns) {
		if (column.mandatory) {
			column.visible = true;
		}
	}

	const auto visible = visibleColumns();
	for (int index = 0; index < d->panelCount; index++) {
		if (d->panels[index]) {
			d->panels[index]->setColumns(visible);
		}
	}

	if (updateEditor && d->columnsEditor) {
		d->columnsEditor->setColumns(d->columns);
	}

	updateContextVariables();
	emit propertiesChanged();
}

QList<TreeNodePtr> DualExplorerDocument::operationNodes(int index) const {
	auto* target = d->panel(index);
	if (!target) {
		return {};
	}

	auto nodes = target->tree()->selectedNodes();
	if (nodes.isEmpty()) {
		if (auto current = target->tree()->currentNode()) {
			nodes.append(current);
		}
	}

	return nodes;
}

std::optional<DirectoryAddress> DualExplorerDocument::nodeAddress(
	const TreeNodePtr& node) const {
	if (!node) {
		return std::nullopt;
	}

	return DirectoryAddress::parse(node->id().toString());
}

bool DualExplorerDocument::copyAddressToOtherPanel() {
	auto* source = activePanel();
	auto* target = d->panel(d->active == 0 ? 1 : 0);
	if (!source || !target) {
		logError(tr("Вторая панель недоступна"));
		return false;
	}

	const auto address = source->currentAddress();
	if (!address.isValid()) {
		logError(tr("Не задан адрес активной панели"));
		return false;
	}

	if (!target->navigateTo(address)) {
		logError(tr("Не удалось открыть адрес «%1» в другой панели")
			.arg(address.displayPath()));
		return false;
	}

	logSuccess(tr("Адрес открыт в другой панели: %1").arg(address.displayPath()));
	return true;
}

bool DualExplorerDocument::swapPanelAddresses() {
	auto* left = d->panel(0);
	auto* right = d->panel(1);
	if (!left || !right) {
		logError(tr("Для обмена адресами нужны две панели"));
		return false;
	}

	const auto leftAddress = left->currentAddress();
	const auto rightAddress = right->currentAddress();
	if (!leftAddress.isValid() || !rightAddress.isValid()) {
		logError(tr("Не заданы адреса обеих панелей"));
		return false;
	}

	if (!left->navigateTo(rightAddress) || !right->navigateTo(leftAddress)) {
		logError(tr("Не удалось обменять адреса панелей"));
		return false;
	}

	logSuccess(tr("Адреса панелей поменялись местами"));
	return true;
}

void DualExplorerDocument::copySelection(bool confirmed) {
	const QList<TreeNodePtr> nodes = operationNodes(d->active);
	if (nodes.isEmpty()) {
		logError(tr("Не выбран элемент для копирования"));
		return;
	}

	auto* sourcePanel = activePanel();
	auto* targetPanel = d->panel(d->active == 0 ? 1 : 0);
	if (!targetPanel || !d->service) {
		logError(tr("Целевая панель недоступна"));
		return;
	}

	QList<DirectoryAddress> sources;
	for (const auto& node : nodes) {
		if (const auto source = nodeAddress(node)) {
			sources.append(*source);
		}
	}

	if (sources.isEmpty()) {
		logError(tr("Некорректные адреса выбранных элементов"));
		return;
	}

	auto targetDirectory = targetPanel->currentAddress();
	if (!targetDirectory.isValid()) {
		logError(tr("Не задан каталог целевой панели"));
		return;
	}

	if (!confirmed) {
		TransferDialog dialog(TransferDialog::Kind::Copy, sources,
			targetDirectory,
			sourcePanel ? sourcePanel->currentAddress() : DirectoryAddress(), this);
		if (dialog.exec() != QDialog::Accepted) {
			logInfo(tr("Копирование отменено"));
			return;
		}
		sources = dialog.sources();
		targetDirectory = dialog.target();
	}

	startOperation(DirectoryOperation::Kind::Copy, sources, targetDirectory);
}

void DualExplorerDocument::moveSelection(bool confirmed) {
	const QList<TreeNodePtr> nodes = operationNodes(d->active);
	if (nodes.isEmpty()) {
		logError(tr("Не выбран элемент для перемещения"));
		return;
	}

	const int sourceIndex = d->active;
	auto* sourcePanel = activePanel();
	auto* targetPanel = d->panel(sourceIndex == 0 ? 1 : 0);
	if (!targetPanel || !d->service) {
		logError(tr("Панели недоступны"));
		return;
	}

	QList<DirectoryAddress> sources;
	for (const auto& node : nodes) {
		if (const auto source = nodeAddress(node)) {
			sources.append(*source);
		}
	}

	if (sources.isEmpty()) {
		logError(tr("Некорректные адреса выбранных элементов"));
		return;
	}

	auto targetDirectory = targetPanel->currentAddress();
	if (!targetDirectory.isValid()) {
		logError(tr("Не задан каталог целевой панели"));
		return;
	}

	if (!confirmed) {
		TransferDialog dialog(TransferDialog::Kind::Move, sources,
			targetDirectory,
			sourcePanel ? sourcePanel->currentAddress() : DirectoryAddress(), this);
		if (dialog.exec() != QDialog::Accepted) {
			logInfo(tr("Перемещение отменено"));
			return;
		}
		sources = dialog.sources();
		targetDirectory = dialog.target();
	}

	startOperation(DirectoryOperation::Kind::Move, sources, targetDirectory);
}

void DualExplorerDocument::makeDirectory() {
	auto* panel = activePanel();
	if (!panel || !d->service) {
		return;
	}

	const auto directory = panel->currentAddress();
	if (!directory.isValid()) {
		logError(tr("Не задан каталог текущей панели"));
		return;
	}

	bool accepted = false;
	const auto name = QInputDialog::getText(this, tr("Новая папка"),
		tr("Имя папки:"), QLineEdit::Normal, tr("Новая папка"), &accepted).trimmed();
	if (!accepted || name.isEmpty()) {
		return;
	}

	if (name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\'))
		|| name == QLatin1String(".") || name == QLatin1String("..")) {
		logError(tr("Имя папки не должно содержать разделителей пути"));
		return;
	}

	QString error;
	const auto target = directory.child(name);
	if (!d->service->createDirectory(target, error)) {
		logError(error);
		return;
	}

	panel->refresh();
	panel->tree()->selectNode(target.toString());
	logSuccess(tr("Создана папка: %1").arg(name));
}

void DualExplorerDocument::renameCurrent() {
	auto* panel = activePanel();
	if (!panel || !d->service) {
		return;
	}

	const auto node = panel->tree()->currentNode();
	if (!node) {
		logError(tr("Не выбран элемент для переименования"));
		return;
	}

	const auto address = nodeAddress(node);
	if (!address) {
		logError(tr("Некорректный адрес элемента"));
		return;
	}

	bool accepted = false;
	const auto name = QInputDialog::getText(this, tr("Переименование"),
		tr("Новое имя:"), QLineEdit::Normal, node->name(), &accepted).trimmed();
	if (!accepted || name.isEmpty() || name == node->name()) {
		return;
	}

	QString error;
	if (!d->service->rename(*address, name, error)) {
		logError(error);
		return;
	}

	panel->refresh();
	if (const auto parent = address->parent()) {
		panel->tree()->selectNode(parent->child(name).toString());
	}
	logSuccess(tr("Переименовано: %1 → %2").arg(node->name(), name));
}

void DualExplorerDocument::removeSelection() {
	const QList<TreeNodePtr> nodes = operationNodes(d->active);
	if (nodes.isEmpty()) {
		logError(tr("Не выбраны элементы для удаления"));
		return;
	}

	const bool permanent = deleteModeIsPermanent();
	const auto answer = QMessageBox::question(this, tr("Удаление"),
		permanent
			? tr("Удалить элементы безвозвратно (%1)?\n%2")
				.arg(nodes.size()).arg(describeNodes(nodes))
			: tr("Переместить элементы в корзину (%1)?\n%2")
				.arg(nodes.size()).arg(describeNodes(nodes)),
		QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
	if (answer != QMessageBox::Yes) {
		return;
	}

	QList<DirectoryAddress> sources;
	for (const auto& node : nodes) {
		if (const auto address = nodeAddress(node)) {
			sources.append(*address);
		}
	}

	startOperation(DirectoryOperation::Kind::Remove, sources, DirectoryAddress(),
		permanent);
}

void DualExplorerDocument::startOperation(DirectoryOperation::Kind kind,
	const QList<DirectoryAddress>& sources, const DirectoryAddress& target,
	bool permanentDelete) {
	if (!d->service || sources.isEmpty()) {
		return;
	}

	if (d->operation && d->operation->isRunning()) {
		logError(tr("Дождитесь завершения текущей операции"));
		return;
	}

	d->operation = new DirectoryOperation(d->service, backgroundTasks(), this);

	// Адреса для итогового вывода: пользователь должен видеть не только
	// количество, но и что именно скопировано или перемещено.
	const QList<DirectoryAddress> operationSources = sources;
	const auto describe = [this, kind, operationSources](bool ok, bool cancelled,
		int completed, const QString& error) {
		if (cancelled) {
			logInfo(tr("Операция отменена, обработано: %1").arg(completed));
			return;
		}

		if (!ok) {
			logError(error);
			return;
		}

		// Каждый обработанный элемент — отдельной строкой с полным адресом:
		// в консоли видно, какие файлы затронуты.
		for (const auto& source : operationSources) {
			logSuccess(source.toString());
		}

		switch (kind) {
		case DirectoryOperation::Kind::Copy:
			logSuccess(tr("Скопировано элементов: %1").arg(completed));
			break;
		case DirectoryOperation::Kind::Move:
			logSuccess(tr("Перемещено элементов: %1").arg(completed));
			break;
		case DirectoryOperation::Kind::Remove:
			logSuccess(tr("Удалено элементов: %1").arg(completed));
			break;
		}
	};

	connect(d->operation, &DirectoryOperation::finished, this,
		[this, describe](bool ok, bool cancelled, int completed, const QString& error) {
			describe(ok, cancelled, completed, error);
			for (int index = 0; index < d->panelCount; index++) {
				if (auto* panel = d->panel(index)) {
					panel->refresh();
				}
			}
		});

	const auto askOverwrite = [this](const DirectoryAddress& source) {
		const auto answer = QMessageBox::question(this, tr("Перезапись"),
			tr("Элемент «%1» уже существует.\nПерезаписать?")
				.arg(source.fileName()),
			QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
		return answer == QMessageBox::Yes;
	};

	const QString taskId = d->operation->start(kind, sources, target, false,
		askOverwrite, permanentDelete);
	if (taskId.isEmpty()) {
		logError(tr("Не удалось начать операцию"));
		return;
	}

	logInfo(tr("Операция запущена, элементов: %1").arg(sources.size()));
}

BackgroundTaskRegistry* DualExplorerDocument::backgroundTasks() const {
	auto context = this->context();
	auto* controller = context ? context->commandController() : nullptr;
	return controller ? controller->backgroundTasks() : nullptr;
}

bool DualExplorerDocument::deleteModeIsPermanent() const {
	auto context = this->context();
	auto* controller = context ? context->commandController() : nullptr;
	if (!controller) {
		return false;
	}

	const auto value = controller->globalContext()->variable(
		QString::fromLatin1(SystemOptions::kExplorerDeleteMode)).toString();
	return value == QLatin1String(SystemOptions::kExplorerDeleteModePermanent);
}

void DualExplorerDocument::editCurrent() {
	auto* panel = activePanel();
	if (!panel) {
		return;
	}

	const auto node = panel->tree()->currentNode();
	if (!node) {
		logError(tr("Не выбран файл для правки"));
		return;
	}

	if (isDirectoryNode(node)) {
		logError(tr("Для правки нужен файл, а не папка"));
		return;
	}

	openFileInEditor(node);
}

void DualExplorerDocument::showSearch() {
	if (!d->searchBar) {
		return;
	}

	// Поиск заполняет панель найденным: подсветка прежнего режима снимается.
	if (auto* panel = activePanel()) {
		panel->clearHighlight();
	}

	d->searchMode = SearchMode::Search;
	d->searchBar->setPlaceholder(tr("Найти файлы и папки"));
	d->searchBar->show();
	d->searchBar->focusSearch();
	syncSearchButtons();
	applySearch();
}

void DualExplorerDocument::showHighlightSearch() {
	if (!d->searchBar) {
		return;
	}

	// Подсветка работает поверх текущего уровня: результаты поиска, если они
	// были открыты, возвращают панель в каталог.
	if (auto* panel = activePanel()) {
		if (panel->isShowingSearchResults()) {
			panel->leaveSearchResults();
		}
	}

	d->searchMode = SearchMode::Highlight;
	d->searchBar->setPlaceholder(tr("Подсветить файлы и папки"));
	d->searchBar->show();
	d->searchBar->focusSearch();
	syncSearchButtons();
	applySearch();
}

void DualExplorerDocument::setSearchMode(SearchMode mode, bool visible) {
	if (!visible) {
		closeSearch();
		return;
	}

	if (mode == SearchMode::Highlight) {
		showHighlightSearch();
	}
	else {
		showSearch();
	}
}

void DualExplorerDocument::closeSearch() {
	if (!d->searchBar) {
		return;
	}

	if (d->searchOperation && d->searchOperation->isRunning()) {
		d->searchOperation->cancel();
	}
	d->runningSearch.reset();
	d->searchMode = SearchMode::None;
	d->searchBar->hide();
	if (auto* panel = activePanel()) {
		panel->clearHighlight();
		if (panel->isShowingSearchResults()) {
			panel->leaveSearchResults();
		}
		panel->focusTree();
	}
	syncSearchButtons();
	updateSearchContext();
	updateContextVariables();
	emit propertiesChanged();
}

DirectorySearchQuery& DualExplorerDocument::queryForMode(SearchMode mode) {
	return mode == SearchMode::Highlight ? d->highlightQuery : d->searchQuery;
}

const DirectorySearchQuery& DualExplorerDocument::queryForMode(SearchMode mode) const {
	return mode == SearchMode::Highlight ? d->highlightQuery : d->searchQuery;
}

void DualExplorerDocument::setSearchParameters(const DirectorySearchQuery& query,
	SearchMode mode) {
	auto& stored = queryForMode(mode);
	stored = query;
	// Строка запроса — не параметр панели свойств: она живёт в строке поиска.
	stored.text.clear();

	if (d->searchBar && (mode == d->searchMode
		|| d->searchMode == SearchMode::None)) {
		const QSignalBlocker block(d->searchBar->input());
		d->searchBar->input()->setText(query.text);
	}
}

void DualExplorerDocument::onQueryParametersChanged(SearchMode mode) {
	// Параметры можно менять, пока открыт другой режим: контекст и панель
	// свойств обновляются всегда, поиск — только для открытого режима.
	updateSearchContext();
	emit propertiesChanged();
	if (!d->searchBar || d->searchBar->isHidden() || d->searchMode != mode) {
		return;
	}

	applySearch();
}

void DualExplorerDocument::openSearchSettings() {
	showProperties(d->searchMode == SearchMode::Highlight
		? QStringLiteral("highlight") : QStringLiteral("search"));
}

void DualExplorerDocument::startSearch(SearchMode mode,
	const DirectorySearchAddress& search) {
	qInfo() << "START SEARCH" << search.toString();
	auto* panel = activePanel();
	auto* registry = backgroundTasks();
	if (!panel || !d->searchBar || mode == SearchMode::None) {
		return;
	}

	if (!registry) {
		// Без реестра задач поиск всё равно выполняется, но без индикации.
		logError(tr("Реестр фоновых задач недоступен"));
	}

	d->runningSearch = Private::RunningSearch{ mode, search };
	d->searchBar->show();
	d->searchBar->setBusy();
	d->searchBar->setMessage(QString());

	if (!d->searchOperation) {
		d->searchOperation = new DirectorySearchOperation(d->service, registry, this);
		connect(d->searchOperation, &DirectorySearchOperation::finished, this,
			[this](const DirectoryEntryList& entries, bool cancelled,
				const QString& error) {
				finishSearch(entries, cancelled, error);
			});
	}

	// Подсветка всегда идёт по текущему уровню, поиск — по адресу и со
	// своей рекурсией.
	auto query = search.query;
	if (mode == SearchMode::Highlight) {
		query.recursive = false;
	}
	d->searchOperation->start(search.root, query);
	syncSearchButtons();
}

void DualExplorerDocument::finishSearch(const DirectoryEntryList& entries,
	bool cancelled, const QString& error) {
	auto* panel = activePanel();
	if (!d->searchBar) {
		return;
	}

	if (!d->runningSearch) {
		return;
	}

	const auto running = *d->runningSearch;
	d->runningSearch.reset();

	if (!error.isEmpty()) {
		logError(error);
		d->searchBar->setMessage(tr("ошибка"));
	}

	if (cancelled) {
		// Поиск отменён: оставляем прежнее состояние панели.
		d->searchBar->setCount(0);
		return;
	}

	if (running.mode == SearchMode::Highlight) {
		// Список и адрес не меняются: помечаем найденное на текущем уровне.
		panel->highlightEntries(entries);
	}
	else if (!panel->showSearchResults(running.address, entries)) {
		d->searchBar->setMessage(tr("ошибка"));
		return;
	}

	d->searchBar->setCount(entries.size());
	updateSearchContext();
	updateContextVariables();
	updateHistoryButtons();
	emit propertiesChanged();
}

void DualExplorerDocument::applySearchAddress(const DirectorySearchAddress& search) {
	qInfo() << "APPLY ADDR" << search.toString();
	if (!d->searchBar) {
		return;
	}

	// Адрес `search://...` — всегда результаты поиска: подсветка прежнего
	// режима снимается, строка поиска переходит в режим поиска.
	if (auto* panel = activePanel()) {
		panel->clearHighlight();
	}

	d->searchMode = SearchMode::Search;
	d->searchBar->setPlaceholder(tr("Найти файлы и папки"));
	setSearchParameters(search.query, SearchMode::Search);
	d->searchBar->show();
	startSearch(SearchMode::Search, search);
}

void DualExplorerDocument::applySearch() {
	auto* panel = activePanel();
	if (!panel || !d->searchBar) {
		return;
	}

	const auto mode = d->searchMode == SearchMode::None
		? SearchMode::Search : d->searchMode;
	auto query = queryForMode(mode);
	query.text = d->searchBar->input()->text();

	if (!query.isValid()) {
		if (d->searchOperation && d->searchOperation->isRunning()) {
			d->searchOperation->cancel();
		}
		d->runningSearch.reset();
		if (mode == SearchMode::Highlight) {
			panel->clearHighlight();
		}
		else {
			panel->clearSearch();
		}
		d->searchBar->setCount(0);
		updateSearchContext();
		updateContextVariables();
		updateHistoryButtons();
		emit propertiesChanged();
		return;
	}

	DirectorySearchAddress search;
	search.root = panel->currentAddress();
	search.query = query;
	startSearch(mode, search);
}

void DualExplorerDocument::syncSearchButtons() {
	const bool visible = d->searchBar && !d->searchBar->isHidden();
	if (d->searchButton) {
		const QSignalBlocker block(d->searchButton);
		d->searchButton->setChecked(visible
			&& d->searchMode == SearchMode::Search);
	}
	if (d->highlightButton) {
		const QSignalBlocker block(d->highlightButton);
		d->highlightButton->setChecked(visible
			&& d->searchMode == SearchMode::Highlight);
	}
}

void DualExplorerDocument::updateSearchContext() {
	if (d->applyingContext) {
		return;
	}

	auto context = this->context();
	if (!context) {
		return;
	}

	const bool visible = d->searchBar && !d->searchBar->isHidden();

	// Пишутся обе группы: панель свойств и соседние документы должны видеть
	// параметры независимо от того, какой режим открыт сейчас.
	const auto writeQuery = [context, visible](const QString& prefix,
		const DirectorySearchQuery& query, bool includeRecursive,
		bool groupVisible) {
		context->setVariable(prefix + QStringLiteral(".visible"), groupVisible);
		context->setVariable(prefix + QStringLiteral(".byName"), query.byName);
		context->setVariable(prefix + QStringLiteral(".byContents"),
			query.byContents);
		context->setVariable(prefix + QStringLiteral(".pattern"),
			searchPatternName(query.pattern));
		context->setVariable(prefix + QStringLiteral(".case"), query.caseSensitive);
		context->setVariable(prefix + QStringLiteral(".files"), query.byFiles);
		context->setVariable(prefix + QStringLiteral(".dirs"), query.byDirectories);
		if (includeRecursive) {
			context->setVariable(prefix + QStringLiteral(".recursive"),
				query.recursive);
		}
	};

	d->applyingContext = true;
	writeQuery(QStringLiteral("search"), d->searchQuery, true,
		visible && d->searchMode == SearchMode::Search);
	writeQuery(QStringLiteral("highlight"), d->highlightQuery, false,
		visible && d->searchMode == SearchMode::Highlight);
	d->applyingContext = false;
}

void DualExplorerDocument::openNode(const TreeNodePtr& node) {
	if (!node || isDirectoryNode(node)) {
		return;
	}

	const auto address = nodeAddress(node);
	if (!address) {
		logError(tr("Некорректный адрес файла"));
		return;
	}

	// 1. Запуск: исполняемый файл открывается системой (как в проводнике).
	if (isLaunchableFile(address->nativePath())) {
		launchFile(*address);
		return;
	}

	// 2. Тип, который открывает сама панель: архив показывается своим
	// содержимым в новом проводнике.
	if (isArchiveFile(address->nativePath())) {
		openArchive(*address);
		return;
	}

	// 3. Остальное открывается в текстовом редакторе.
	openFileInEditor(node);
}

void DualExplorerDocument::launchFile(const DirectoryAddress& address) {
	const auto path = address.nativePath();
	if (!QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
		logError(tr("Не удалось запустить файл: %1").arg(path));
		return;
	}

	logSuccess(tr("Запуск: %1").arg(path));
}

void DualExplorerDocument::openArchive(const DirectoryAddress& address) {
	auto context = this->context();
	auto* controller = context ? context->commandController() : nullptr;
	if (!controller) {
		logError(tr("Контроллер команд недоступен"));
		return;
	}

	const QString documentId = QUuid::createUuid().toString(QUuid::WithoutBraces);
	const QMap<QString, QString> arguments = {
		{ QStringLiteral("action"), QStringLiteral("create") },
		{ QStringLiteral("target"), QStringLiteral("directory-explorer") },
		{ QStringLiteral("id"), documentId },
		{ QStringLiteral("location"), QStringLiteral("zip://%1!/")
			.arg(address.nativePath()) },
	};

	if (!controller->executeCommand(QStringLiteral("documents"), arguments)) {
		logError(tr("Не удалось открыть архив: %1").arg(address.nativePath()));
	}
}

void DualExplorerDocument::openFileInEditor(const TreeNodePtr& node) {
	const auto address = nodeAddress(node);
	if (!address) {
		logError(tr("Некорректный адрес файла"));
		return;
	}

	if (address->scheme() == DirectoryAddress::Scheme::File
		|| address->scheme() == DirectoryAddress::Scheme::Lan) {
		auto context = this->context();
		auto* controller = DocumentsUiController::from(context);
		auto* window = controller ? controller->mainWindow() : nullptr;
		if (!window) {
			logError(tr("Главное окно недоступно"));
			return;
		}

		window->openFile(address->nativePath());
		return;
	}

	openContentInEditor(node);
}

void DualExplorerDocument::openContentInEditor(const TreeNodePtr& node) {
	if (!d->service) {
		return;
	}

	const auto address = nodeAddress(node);
	if (!address) {
		return;
	}

	QString error;
	const auto data = d->service->readFile(*address, error);
	if (!error.isEmpty()) {
		logError(error);
		return;
	}

	if (data.contains('\0')) {
		logError(tr("Двоичный файл нельзя открыть в текстовом редакторе"));
		return;
	}

	auto context = this->context();
	auto* controller = context ? context->commandController() : nullptr;
	if (!controller) {
		logError(tr("Контроллер команд недоступен"));
		return;
	}

	const QString documentId = QUuid::createUuid().toString(QUuid::WithoutBraces);
	const QMap<QString, QString> arguments = {
		{ QStringLiteral("action"), QStringLiteral("create") },
		{ QStringLiteral("target"), QStringLiteral("text-editor") },
		{ QStringLiteral("id"), documentId },
		{ QStringLiteral("title"), node->name() },
		{ QStringLiteral("data"), QString::fromUtf8(data) },
	};

	if (!controller->executeCommand(QStringLiteral("documents"), arguments)) {
		logError(tr("Не удалось открыть файл в редакторе"));
	}
}

void DualExplorerDocument::refresh() {
	for (int index = 0; index < 2; index++) {
		auto* panel = d->panel(index);
		if (!panel) {
			continue;
		}

		if (!panel->currentAddress().isValid() && d->service) {
			panel->navigateTo(d->service->home());
			continue;
		}

		panel->refresh();
	}
}

bool DualExplorerDocument::save() {
	// Состояние живёт в переменных контекста, отдельного сохранения нет.
	return true;
}

QWidget* DualExplorerDocument::createPropertiesEditor(QWidget* parent) {
	auto* editor = DocumentWidget::createPropertiesEditor(parent);
	auto* form = qobject_cast<QFormLayout*>(editor->layout());
	if (!form) {
		return editor;
	}

	auto describe = [this](int index) -> QString {
		const auto* target = d->panel(index);
		if (!target || !target->currentAddress().isValid()) {
			return tr("не задан");
		}
		return target->currentAddress().toString();
	};

	QList<QLabel*> addressLabels;
	for (int index = 0; index < d->panelCount; index++) {
		auto* label = new QLabel(editor);
		label->setWordWrap(true);
		label->setTextInteractionFlags(Qt::TextSelectableByMouse);
		addressLabels.append(label);
		const auto alias = d->panels[index]->alias();
		form->addRow(d->panelCount == 1
			? tr("Панель [%1]:").arg(alias)
			: (index == 0 ? tr("Левая панель [%1]:").arg(alias)
				: tr("Правая панель [%1]:").arg(alias)), label);
	}

	auto* activeLabel = new QLabel(editor);
	activeLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
	form->addRow(tr("Активная:"), activeLabel);

	auto updateLabels = [this, addressLabels, activeLabel, describe] {
		for (int index = 0; index < addressLabels.size(); index++) {
			addressLabels.at(index)->setText(describe(index));
		}
		activeLabel->setText(d->panelCount == 1
			? tr("единственная")
			: (d->active == 0 ? tr("левая") : tr("правая")));
	};
	updateLabels();

	for (int index = 0; index < d->panelCount; index++) {
		connect(d->panels[index], &DualExplorerPanel::addressChanged,
			addressLabels.at(index),
			[updateLabels](const DirectoryAddress&) { updateLabels(); });
	}
	connect(this, &DualExplorerDocument::activePanelChanged, activeLabel,
		[updateLabels](int) { updateLabels(); });

	return editor;
}

QList<DocumentPropertyGroup> DualExplorerDocument::createPropertyGroups(QWidget* parent) {
	DocumentPropertyGroup view;
	view.id = QStringLiteral("view");
	view.title = tr("Вид");
	view.expanded = true;

	auto* properties = new PropertiesListWidget(parent);
	properties->setObjectName(QStringLiteral("DualExplorerViewProperties"));
	properties->setHeaderVisible(false);
	properties->setScrollable(false);

	PropertyData hidden;
	hidden.id = QStringLiteral("showHidden");
	hidden.label = tr("Скрытые элементы");
	hidden.type = PropertyType::Boolean;
	hidden.value = activePanel() && activePanel()->showHidden();
	hidden.defaultValue = false;
	hidden.tooltip = tr("Показывать скрытые файлы и каталоги в активной панели (Ctrl+H)");

	PropertyData history;
	history.id = QStringLiteral("history.depth");
	history.label = tr("Глубина истории");
	history.type = PropertyType::Number;
	history.value = d->historyDepth;
	history.defaultValue = 50;
	history.minVal = 1;
	history.maxVal = 1000;
	history.step = 1;
	history.tooltip = tr("Сколько переходов по каталогам хранить для кнопок «Назад» и «Вперёд»");
	properties->setProperties({ hidden, history });

	connect(properties, &PropertiesListWidget::propertyChanged, this,
		[this](const QString& id, const QVariant& value) {
			if (id == QLatin1String("history.depth")) {
				setHistoryDepth(value.toInt());
				return;
			}
			if (id != QLatin1String("showHidden")) {
				return;
			}

			if (auto* panel = activePanel()) {
				panel->setShowHidden(value.toBool());
			}
		});

	view.editor = properties;

	DocumentPropertyGroup columns;
	columns.id = QStringLiteral("columns");
	columns.title = tr("Колонки");
	columns.expanded = true;
	d->columnsEditor = new ExplorerColumnsEditor(d->columns, parent);
	d->columnsEditor->setObjectName(QStringLiteral("DualExplorerColumnsEditor"));
	columns.editor = d->columnsEditor;
	connect(d->columnsEditor, &ExplorerColumnsEditor::columnsChanged, this,
		[this](const QList<DrillDownColumn>& columns) {
			applyColumns(columns, false);
		});

	// Параметры поиска и подсветки — две независимые группы: у каждой свой
	// набор `search.*`/`highlight.*`, общая только строка запроса.
	const auto createQueryGroup = [this, parent](SearchMode mode,
		bool includeRecursive) -> DocumentPropertyGroup {
		const bool highlight = mode == SearchMode::Highlight;
		const QString prefix = highlight
			? QStringLiteral("highlight") : QStringLiteral("search");
		const auto& query = queryForMode(mode);

		DocumentPropertyGroup group;
		group.id = prefix;
		group.title = highlight
			? tr("Параметры подсветки") : tr("Параметры поиска");
		group.expanded = false;

		auto* properties = new PropertiesListWidget(parent);
		properties->setObjectName(highlight
			? QStringLiteral("DualExplorerHighlightProperties")
			: QStringLiteral("DualExplorerSearchProperties"));
		properties->setHeaderVisible(false);
		properties->setScrollable(false);

		PropertyData byName;
		byName.id = prefix + QStringLiteral(".byName");
		byName.label = tr("Поиск по имени");
		byName.type = PropertyType::Boolean;
		byName.value = query.byName;
		byName.defaultValue = true;
		byName.tooltip = tr("Искать по имени файла или каталога");

		PropertyData byContents;
		byContents.id = prefix + QStringLiteral(".byContents");
		byContents.label = tr("Поиск по содержимому");
		byContents.type = PropertyType::Boolean;
		byContents.value = query.byContents;
		byContents.defaultValue = false;
		byContents.tooltip = tr("Искать текст внутри файлов; способы можно включать вместе");

		PropertyData pattern;
		pattern.id = prefix + QStringLiteral(".pattern");
		pattern.label = tr("Как искать");
		pattern.type = PropertyType::Combo;
		pattern.comboOptions = { tr("Текст"), tr("Regex"), tr("Упрощённый") };
		pattern.value = searchPatternLabel(query.pattern);

		PropertyData caseSensitive;
		caseSensitive.id = prefix + QStringLiteral(".case");
		caseSensitive.label = tr("Учитывать регистр");
		caseSensitive.type = PropertyType::Boolean;
		caseSensitive.value = query.caseSensitive;
		caseSensitive.defaultValue = false;

		PropertyData files;
		files.id = prefix + QStringLiteral(".files");
		files.label = tr("Поиск файлов");
		files.type = PropertyType::Boolean;
		files.value = query.byFiles;
		files.defaultValue = true;
		files.tooltip = tr("Искать файлы: по имени и содержимому");

		PropertyData directories;
		directories.id = prefix + QStringLiteral(".dirs");
		directories.label = tr("Поиск папок");
		directories.type = PropertyType::Boolean;
		directories.value = query.byDirectories;
		directories.defaultValue = true;
		directories.tooltip = tr("Искать каталоги по имени (содержимое каталога не читается)");

		QList<PropertyData> propertiesList = { byName, byContents, pattern,
			caseSensitive, files, directories };

		if (includeRecursive) {
			PropertyData recursive;
			recursive.id = prefix + QStringLiteral(".recursive");
			recursive.label = tr("Рекурсивно");
			recursive.type = PropertyType::Boolean;
			recursive.value = query.recursive;
			recursive.defaultValue = false;
			recursive.tooltip = tr("Искать во вложенных каталогах; выключено — "
				"только текущая папка");
			propertiesList.append(recursive);
		}

		properties->setProperties(propertiesList);
		group.editor = properties;

		connect(properties, &PropertiesListWidget::propertyChanged, this,
			[this, mode](const QString& id, const QVariant& value) {
				auto& query = queryForMode(mode);
				const auto field = id.section(QLatin1Char('.'), 1);
				if (field == QLatin1String("byName")) {
					query.byName = value.toBool();
				}
				else if (field == QLatin1String("byContents")) {
					query.byContents = value.toBool();
				}
				else if (field == QLatin1String("pattern")) {
					query.pattern = searchPatternFromLabel(value.toString());
				}
				else if (field == QLatin1String("case")) {
					query.caseSensitive = value.toBool();
				}
				else if (field == QLatin1String("files")) {
					query.byFiles = value.toBool();
				}
				else if (field == QLatin1String("dirs")) {
					query.byDirectories = value.toBool();
				}
				else if (field == QLatin1String("recursive")) {
					query.recursive = value.toBool();
				}
				else {
					return;
				}

				onQueryParametersChanged(mode);
			});

		return group;
	};

	DocumentPropertyGroup search = createQueryGroup(SearchMode::Search, true);
	DocumentPropertyGroup highlight = createQueryGroup(SearchMode::Highlight, false);
	return { view, search, highlight, columns };
}

void DualExplorerDocument::showEmptyAreaContextMenu(const QPoint& globalPos) {
	QMenu menu(this);
	auto* newFolder = menu.addAction(tr("Новая папка"));
	newFolder->setShortcut(QKeySequence(QStringLiteral("F7")));
	connect(newFolder, &QAction::triggered, this, [this] { makeDirectory(); });

	auto* paste = menu.addAction(tr("Вставить"));
	paste->setShortcut(QKeySequence::Paste);
	const auto* mime = QGuiApplication::clipboard()->mimeData();
	paste->setEnabled(mime && mime->hasUrls());
	connect(paste, &QAction::triggered, this, [this] { pasteFromSystemClipboard(); });

	menu.addSeparator();
	auto* refresh = menu.addAction(tr("Обновить"));
	refresh->setShortcut(QKeySequence(QStringLiteral("Ctrl+R")));
	connect(refresh, &QAction::triggered, this, [this] {
		if (auto* panel = activePanel()) {
			panel->refresh();
		}
	});

	menu.exec(globalPos);
}

void DualExplorerDocument::showNodeContextMenu(const TreeNodePtr& node,
	const QPoint& globalPos) {
	if (!node) {
		return;
	}

	if (auto* panel = activePanel()) {
		panel->tree()->selectNode(node->id().toString());
	}

	const auto nodes = operationNodes(d->active);
	const bool hasNodes = !nodes.isEmpty();
	const bool single = nodes.size() == 1;
	const bool singleFile = single && !isDirectoryNode(nodes.first());
	const bool hasLocalNodes = !localOperationNodes().isEmpty();
	const bool hasClipboardFiles = !localClipboardUrls().isEmpty();
	const bool hasOtherPanel = d->panelCount > 1
		&& d->panel(d->active == 0 ? 1 : 0);

	QMenu menu(this);
	const auto addAction = [&menu](const QString& text, bool enabled) {
		auto* action = menu.addAction(text);
		action->setEnabled(enabled);
		return action;
	};

	auto* editAction = addAction(tr("Редактировать (F4)"), singleFile);
	auto* copyAction = addAction(tr("Копировать в другую панель (F5)"),
		hasNodes && hasOtherPanel);
	auto* moveAction = addAction(tr("Переместить в другую панель (F6)"),
		hasNodes && hasOtherPanel);
	auto* newFolderAction = addAction(tr("Новая папка (F7)"), true);
	auto* renameAction = addAction(tr("Переименовать (F2)"), single);
	auto* removeAction = addAction(tr("Удалить (F8)"), hasNodes);

	menu.addSeparator();
	auto* copyPathAction = addAction(tr("Копировать путь"), hasNodes);
	auto* copyNameAction = addAction(tr("Копировать имя файла"), singleFile);
	auto* clipboardCopyAction = addAction(tr("Копировать в буфер обмена (Shift+F5)"), hasLocalNodes);
	auto* clipboardCutAction = addAction(tr("Вырезать (Ctrl+X)"), hasLocalNodes);
	auto* pasteAction = addAction(tr("Вставить из буфера обмена"), hasClipboardFiles);

	menu.addSeparator();
	auto* propertiesAction = addAction(tr("Свойства"), true);

	connect(editAction, &QAction::triggered, this, &DualExplorerDocument::editCurrent);
	// Сигнал несёт `checked`; подтверждение операции запрашивается всегда.
	connect(copyAction, &QAction::triggered, this,
		[this] { copySelection(); });
	connect(moveAction, &QAction::triggered, this,
		[this] { moveSelection(); });
	connect(newFolderAction, &QAction::triggered, this,
		&DualExplorerDocument::makeDirectory);
	connect(renameAction, &QAction::triggered, this,
		&DualExplorerDocument::renameCurrent);
	connect(removeAction, &QAction::triggered, this,
		&DualExplorerDocument::removeSelection);
	connect(copyPathAction, &QAction::triggered, this,
		&DualExplorerDocument::copyPathToClipboard);
	connect(copyNameAction, &QAction::triggered, this,
		&DualExplorerDocument::copyNameToClipboard);
	connect(clipboardCopyAction, &QAction::triggered, this,
		&DualExplorerDocument::copyToSystemClipboard);
	connect(clipboardCutAction, &QAction::triggered, this,
		[this] { cutToSystemClipboard(); });
	connect(pasteAction, &QAction::triggered, this,
		&DualExplorerDocument::pasteFromSystemClipboard);
	connect(propertiesAction, &QAction::triggered, this,
		[this, node] { showNodeProperties(node); });

	menu.exec(globalPos);
}

QList<TreeNodePtr> DualExplorerDocument::localOperationNodes() const {
	QList<TreeNodePtr> result;
	for (const auto& node : operationNodes(d->active)) {
		const auto address = nodeAddress(node);
		if (!address || address->nativePath().isEmpty()) {
			continue;
		}

		if (address->scheme() == DirectoryAddress::Scheme::File
			|| address->scheme() == DirectoryAddress::Scheme::Lan) {
			result.append(node);
		}
	}

	return result;
}

void DualExplorerDocument::copyPathToClipboard() {
	QStringList paths;
	for (const auto& node : operationNodes(d->active)) {
		const auto address = nodeAddress(node);
		if (!address) {
			continue;
		}

		const auto path = address->displayPath();
		paths.append(path.isEmpty() ? address->toString() : path);
	}

	if (paths.isEmpty()) {
		logError(tr("Не выбран элемент для копирования пути"));
		return;
	}

	if (auto* clipboard = QGuiApplication::clipboard()) {
		clipboard->setText(paths.join(QLatin1Char('\n')));
		logSuccess(tr("Путь скопирован в буфер обмена"));
	}
}

void DualExplorerDocument::copyNameToClipboard() {
	const auto nodes = operationNodes(d->active);
	if (nodes.size() != 1 || isDirectoryNode(nodes.first())) {
		return;
	}

	const auto name = nodes.first()->name();
	if (auto* clipboard = QGuiApplication::clipboard()) {
		clipboard->setText(name);
		logSuccess(tr("Имя файла скопировано: %1").arg(name));
	}
}

void DualExplorerDocument::copyToSystemClipboard() {
	const auto nodes = localOperationNodes();
	if (nodes.isEmpty()) {
		logError(tr("Нет локальных файлов для копирования"));
		return;
	}

	QStringList paths;
	for (const auto& node : nodes) {
		const auto address = nodeAddress(node);
		if (address && !address->nativePath().isEmpty()) {
			paths.append(address->nativePath());
		}
	}

	if (paths.isEmpty()) {
		logError(tr("Нет локальных файлов для копирования"));
		return;
	}

	if (!putPathsToSystemClipboard(paths, false)) {
		return;
	}

	logSuccess(tr("Скопировано в буфер обмена: %1").arg(paths.size()));
}

bool DualExplorerDocument::cutToSystemClipboard() {
	const auto nodes = localOperationNodes();
	if (nodes.isEmpty()) {
		logError(tr("Нет локальных файлов для вырезания"));
		return false;
	}

	QStringList paths;
	for (const auto& node : nodes) {
		const auto address = nodeAddress(node);
		if (address && !address->nativePath().isEmpty()) {
			paths.append(address->nativePath());
		}
	}

	if (paths.isEmpty()) {
		logError(tr("Нет локальных файлов для вырезания"));
		return false;
	}

	if (!putPathsToSystemClipboard(paths, true)) {
		return false;
	}

	logSuccess(tr("Вырезано в буфер обмена: %1").arg(paths.size()));
	return true;
}

bool DualExplorerDocument::putPathsToSystemClipboard(const QStringList& paths,
	bool cut) {
	if (paths.isEmpty()) {
		return false;
	}

	auto* clipboard = QGuiApplication::clipboard();
	if (!clipboard) {
		logError(tr("Буфер обмена недоступен"));
		return false;
	}

	QList<QUrl> urls;
	for (const auto& path : paths) {
		urls.append(QUrl::fromLocalFile(path));
	}

	const auto text = paths.join(QLatin1Char('\n'));
	const auto cutPayload = text.toUtf8();

	// Windows иногда ненадолго удерживает буфер обмена другим процессом.
	// Пробуем несколько раз, не блокируя интерфейс надолго.
	for (int attempt = 0; attempt < 5; attempt++) {
		auto* mime = new QMimeData;
		mime->setUrls(urls);
		mime->setText(text);
		if (cut) {
			mime->setData(kCutFilesMimeType, cutPayload);
		}
		clipboard->setMimeData(mime);

		const auto* stored = clipboard->mimeData();
		if (stored && stored->hasUrls()
			&& (!cut || stored->hasFormat(kCutFilesMimeType))) {
			return true;
		}

		QCoreApplication::processEvents(QEventLoop::AllEvents, 30);
		QThread::msleep(20);
	}

	logError(tr("Не удалось записать файлы в буфер обмена"));
	return false;
}

void DualExplorerDocument::pasteFromSystemClipboard() {
	auto* panel = activePanel();
	if (!panel || !d->service) {
		return;
	}

	const auto targetDirectory = panel->currentAddress();
	if (!targetDirectory.isValid()) {
		logError(tr("Не задан каталог текущей панели"));
		return;
	}

	const auto urls = localClipboardUrls();
	if (urls.isEmpty()) {
		logError(tr("В буфере обмена нет локальных файлов"));
		return;
	}

	// Признак «вырезано» ставит только сам проводник. Буфер другого
	// приложения такого типа не содержит — значит, выполняется копирование.
	const auto* mime = QGuiApplication::clipboard()
		? QGuiApplication::clipboard()->mimeData() : nullptr;
	const bool cut = mime && mime->hasFormat(kCutFilesMimeType);

	bool overwrite = false;
	bool asked = false;
	int pasted = 0;
	QStringList pastedPaths;
	for (const auto& url : urls) {
		const auto source = DirectoryAddress::fromLocalPath(url.toLocalFile());
		if (!source.isValid()) {
			continue;
		}

		if (const auto parent = source.parent(); parent && *parent == targetDirectory) {
			logInfo(tr("Пропущен %1: элемент уже находится в этой папке")
				.arg(source.fileName()));
			continue;
		}

		QString error;
		while (true) {
			const bool ok = cut
				? d->service->move(source, targetDirectory, overwrite, error)
				: d->service->copy(source, targetDirectory, overwrite, error);
			if (ok) {
				pasted++;
				const auto target = targetDirectory.child(source.fileName());
				if (!target.nativePath().isEmpty()) {
					pastedPaths.append(target.nativePath());
				}
				break;
			}

			if (!asked && error.contains(tr("уже существует"), Qt::CaseInsensitive)) {
				const auto answer = QMessageBox::question(this, tr("Вставка"),
					tr("Элемент «%1» уже существует в «%2».\nПерезаписать?")
						.arg(source.fileName(), targetDirectory.displayPath()),
					QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
				if (answer != QMessageBox::Yes) {
					return;
				}

				asked = true;
				overwrite = true;
				continue;
			}

			logError(error);
			break;
		}
	}

	if (pasted > 0) {
		panel->refresh();
		if (cut) {
			logSuccess(tr("Перемещено элементов: %1").arg(pasted));
			// Вырезание одноразовое: в буфере остаются обычные URL, поэтому
			// повторная вставка снова копирует.
			if (!pastedPaths.isEmpty()) {
				putPathsToSystemClipboard(pastedPaths, false);
			}
		}
		else {
			logSuccess(tr("Вставлено элементов: %1").arg(pasted));
		}
	}
}

void DualExplorerDocument::showNodeProperties(const TreeNodePtr& node) {
	if (!node) {
		return;
	}

	QDialog dialog(this);
	dialog.setWindowTitle(tr("Свойства: %1").arg(node->name()));

	auto* layout = new QVBoxLayout(&dialog);
	auto* form = new QFormLayout;

	const auto addValue = [form, &dialog](const QString& label, const QString& value) {
		auto* editor = new QLineEdit(value.isEmpty() ? QStringLiteral("—") : value, &dialog);
		editor->setReadOnly(true);
		editor->setCursorPosition(0);
		editor->setToolTip(value);
		form->addRow(label, editor);
	};

	const auto properties = node->properties();
	const auto address = DirectoryAddress::parse(node->id().toString());

	addValue(tr("Имя:"), node->name());
	addValue(tr("Адрес:"), node->id().toString());
	if (address) {
		addValue(tr("Путь:"), address->displayPath());
		addValue(tr("Источник:"), address->schemeName());
	}
	addValue(tr("Размер:"),
		properties.value(DrillDownNodeProperty::sizeText()).toString());
	addValue(tr("Изменён:"),
		properties.value(DrillDownNodeProperty::modifiedText()).toString());
	addValue(tr("Тип:"), properties.value(DrillDownNodeProperty::type()).toString());
	addValue(tr("Атрибуты:"),
		properties.value(DrillDownNodeProperty::attributes()).toString());
	addValue(tr("Каталог:"),
		properties.value(DrillDownNodeProperty::isDirectory()).toBool()
			? tr("да") : tr("нет"));

	// Остальные свойства узла показываем как есть: меню «Свойства» должно
	// зависеть от самого узла, а набор свойств у источников разный.
	const QStringList known = {
		QStringLiteral("size"), DrillDownNodeProperty::sizeText(),
		QStringLiteral("modified"), DrillDownNodeProperty::modifiedText(),
		DrillDownNodeProperty::type(), DrillDownNodeProperty::attributes(),
		DrillDownNodeProperty::isDirectory(), QStringLiteral("isHidden"),
		QStringLiteral("isReadOnly"), QStringLiteral("isSymLink"),
		kLocation, QStringLiteral("glyph"),
		QStringLiteral("icon"),
	};
	for (auto it = properties.constBegin(); it != properties.constEnd(); it++) {
		if (known.contains(it.key())) {
			continue;
		}

		QString value;
		if (it.value().metaType().id() == QMetaType::QDateTime) {
			value = it.value().toDateTime().toString(QStringLiteral("dd.MM.yyyy HH:mm"));
		}
		else if (it.value().metaType().id() == QMetaType::Bool) {
			value = it.value().toBool() ? tr("да") : tr("нет");
		}
		else {
			value = it.value().toString();
		}
		addValue(it.key() + QLatin1Char(':'), value);
	}

	layout->addLayout(form);

	auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	layout->addWidget(buttons);

	dialog.resize(560, 360);
	dialog.exec();
}

void DualExplorerDocument::onContextAttached() {
	// `path` — второе имя `location`: документ находится по обоим именам.
	if (const auto ctx = context()) {
		ctx->setVariableAlias(kPathAlias, kLocation);
	}

	if (!d->service) {
		return;
	}

	const bool single = d->panelCount == 1;
	const QString leftName = single ? kLocation : kLeftLocation;
	const auto leftText = hasVariable(leftName)
		? variable(leftName).toString() : QString();
	const auto rightText = !single && hasVariable(kRightLocation)
		? variable(kRightLocation).toString() : QString();
	const bool rightActive = !single && hasVariable(kActivePanel)
		&& variable(kActivePanel).toString().compare(QLatin1String("right"),
			Qt::CaseInsensitive) == 0;

	{
		ContextGuard guard(d->applyingContext);

		const auto home = d->service->home();
		if (leftText.isEmpty() || !d->panels[0]->navigateTo(leftText)) {
			d->panels[0]->navigateTo(home);
		}
		if (d->panelCount > 1
			&& (rightText.isEmpty() || !d->panels[1]->navigateTo(rightText))) {
			d->panels[1]->navigateTo(home);
		}

		setActivePanel(rightActive ? 1 : 0, false);
	}

	if (hasVariable(kColumns)) {
		applyColumns(columnsFromJson(variable(kColumns).toString(), d->columns),
			true);
	}
	if (hasVariable(kHistoryDepth)) {
		const int depth = qBound(1, variable(kHistoryDepth).toInt(), 1000);
		d->historyDepth = depth;
		for (int index = 0; index < d->panelCount; index++) {
			d->panels[index]->setHistoryDepth(depth);
		}
	}

	updateContextVariables();
	updateSearchContext();
	// Восстановленный `location` мог не изменить активную панель (она уже
	// стоит на этом каталоге), поэтому заголовок обновляем явно.
	updateTitleFromActivePanel();
}

void DualExplorerDocument::applyDocumentVariable(const QString& name,
	const QVariant& value) {
	if (d->applyingContext) {
		return;
	}

	if (name == kLeftLocation || name == kRightLocation || name == kLocation) {
		const int index = name == kRightLocation ? 1
			: (name == kLeftLocation ? 0 : d->active);
		auto* target = d->panel(index);
		const auto text = value.toString().trimmed();
		if (!target || text.isEmpty()) {
			return;
		}

		ContextGuard guard(d->applyingContext);
		if (!target->navigateTo(text)) {
			logError(tr("Не удалось перейти по адресу «%1»").arg(text));
			return;
		}

		const auto canonical = target->currentAddress().toString();
		if (canonical != text) {
			setDocumentVariable(name, canonical);
		}

		if (index == d->active) {
			setDocumentVariable(kLocation, canonical);
		}
		return;
	}

	if (name == kActivePanel) {
		const bool right = d->panelCount > 1
			&& value.toString().compare(QLatin1String("right"),
				Qt::CaseInsensitive) == 0;
		setActivePanel(right ? 1 : 0, false);
		return;
	}

	if (name == kColumns) {
		ContextGuard guard(d->applyingContext);
		applyColumns(columnsFromJson(value.toString(), d->columns), true);
		return;
	}

	if (name == kHistoryDepth) {
		ContextGuard guard(d->applyingContext);
		d->historyDepth = qBound(1, value.toInt(), 1000);
		for (int index = 0; index < d->panelCount; index++) {
			d->panels[index]->setHistoryDepth(d->historyDepth);
		}
		updateHistoryButtons();
		return;
	}

	// Параметры поиска и подсветки — тоже переменные контекста: запись по
	// `search.*`/`highlight.*` меняет поля панели свойств, а `*.visible`
	// открывает или закрывает строку в нужном режиме.
	const auto prefix = name.section(QLatin1Char('.'), 0, 0);
	if (prefix != QLatin1String("search")
		&& prefix != QLatin1String("highlight")) {
		return;
	}

	const auto mode = prefix == QLatin1String("highlight")
		? SearchMode::Highlight : SearchMode::Search;
	const auto field = name.section(QLatin1Char('.'), 1);
	if (field.isEmpty()) {
		return;
	}

	if (field == QLatin1String("visible")) {
		if (value.toBool()) {
			setSearchMode(mode, true);
		}
		else if (d->searchMode == mode) {
			closeSearch();
		}
		return;
	}

	auto& query = queryForMode(mode);
	if (field == QLatin1String("byName")) {
		query.byName = value.toBool();
	}
	else if (field == QLatin1String("byContents")) {
		query.byContents = value.toBool();
	}
	else if (field == QLatin1String("pattern")) {
		query.pattern = searchPatternFromName(value.toString());
	}
	else if (field == QLatin1String("case")) {
		query.caseSensitive = value.toBool();
	}
	else if (field == QLatin1String("files")) {
		query.byFiles = value.toBool();
	}
	else if (field == QLatin1String("dirs")) {
		query.byDirectories = value.toBool();
	}
	else if (field == QLatin1String("recursive")) {
		query.recursive = value.toBool();
	}
	else {
		return;
	}

	onQueryParametersChanged(mode);
}

void DualExplorerDocument::updateContextVariables() {
	if (d->applyingContext || !context()) {
		return;
	}

	ContextGuard guard(d->applyingContext);

	const auto* left = d->panel(0);
	if (left && left->currentAddress().isValid()) {
		setDocumentVariable(d->panelCount == 1 ? kLocation : kLeftLocation,
			left->currentAddress().toString());
	}
	if (d->panelCount > 1) {
		const auto* right = d->panel(1);
		if (right && right->currentAddress().isValid()) {
			setDocumentVariable(kRightLocation, right->currentAddress().toString());
		}
	}

	setDocumentVariable(kActivePanel, d->panelCount == 1
		? QStringLiteral("main")
		: (d->active == 0 ? QStringLiteral("left") : QStringLiteral("right")));

	// `location` — каталог активной панели (он же подсказка вкладки); в
	// результатах поиска — адрес `search://...`.
	const auto* active = activePanel();
	if (active && active->currentAddress().isValid()) {
		setDocumentVariable(kLocation, active->addressText());
	}
	if (active) {
		setDocumentVariable(kPanelAlias, active->alias());
	}

	QJsonArray aliases;
	for (int index = 0; index < d->panelCount; index++) {
		if (d->panels[index]) {
			aliases.append(d->panels[index]->alias());
		}
	}
	setDocumentVariable(kPanelAliases,
		QString::fromUtf8(QJsonDocument(aliases).toJson(QJsonDocument::Compact)));
	setDocumentVariable(kColumns, columnsJson());
	setDocumentVariable(kHistoryDepth, d->historyDepth);

	updateTitleFromActivePanel();
}

void DualExplorerDocument::updateTitleFromActivePanel() {
	// Заголовок, пришедший из контекста (команда, внешняя запись), важнее
	// производного: запоминаем производный и сравниваем с ним.
	const auto current = hasVariable(kTitle)
		? variable(kTitle).toString() : title();
	// Заголовок типа («Проводник»/«Проводник (одна панель)») приходит из
	// WidgetRegistry и не является явным заголовком пользователя: иначе он
	// навсегда «закреплялся» бы и вкладка не менялась при входе в каталоги.
	const QString typeTitle = d->panelCount == 1
		? tr("Проводник (одна панель)") : tr("Проводник");
	if (!d->titlePinned && !current.isEmpty() && current != typeTitle
		&& current != d->derivedTitle) {
		d->titlePinned = true;
	}
	if (d->titlePinned) {
		if (!current.isEmpty()) {
			return;
		}
		// Явный заголовок сняли пустым значением — снова каталог панели.
		d->titlePinned = false;
	}

	QString next = tr("Проводник");
	if (const auto* active = activePanel()) {
		if (active->isShowingSearchResults() && !active->searchTitle().isEmpty()) {
			next = active->searchTitle();
		}
		else if (active->currentAddress().isValid()) {
			const auto address = active->currentAddress();
			// У корня имени нет — подписываем вкладку самим путём.
			const auto name = address.fileName();
			const auto path = address.displayPath();
			next = name.isEmpty() ? path : name;
			if (next.isEmpty()) {
				next = tr("Проводник");
			}
		}
	}

	d->derivedTitle = next;
	setTitle(next);
}

void DualExplorerDocument::keyPressEvent(QKeyEvent* event) {
	if (event && event->key() == Qt::Key_Tab) {
		switchPanel();
		event->accept();
		return;
	}

	DocumentWidget::keyPressEvent(event);
}

bool DualExplorerDocument::eventFilter(QObject* watched, QEvent* event) {
	if (event && event->type() == QEvent::KeyPress) {
		auto* keyEvent = static_cast<QKeyEvent*>(event);

		// Alt+символ открывает поиск и сразу переносит в поле нажатый символ:
		// подсветка запускается без мыши и отдельных горячих клавиш.
		if ((keyEvent->modifiers() & Qt::AltModifier) != 0
			&& !keyEvent->text().isEmpty()
			&& keyEvent->text().at(0).isPrint()) {
			if (auto* receiver = qobject_cast<QWidget*>(watched);
				receiver && (receiver == this || isAncestorOf(receiver))) {
				showHighlightSearch();
				d->searchBar->input()->setText(keyEvent->text());
				return true;
			}
		}

		if (keyEvent->key() == Qt::Key_Tab || keyEvent->key() == Qt::Key_Backtab) {
			auto* receiver = qobject_cast<QWidget*>(watched);
			if (receiver && (receiver == this || isAncestorOf(receiver))) {
				switchPanel();
				return true;
			}
		}
	}

	return DocumentWidget::eventFilter(watched, event);
}

void DualExplorerDocument::logError(const QString& message) {
	if (auto context = this->context()) {
		if (auto* controller = context->commandController()) {
			controller->printError(QStringLiteral("directory-explorer: %1").arg(message));
		}
	}
}

void DualExplorerDocument::logSuccess(const QString& message) {
	if (auto context = this->context()) {
		if (auto* controller = context->commandController()) {
			controller->printSuccess(QStringLiteral("directory-explorer: %1").arg(message));
		}
	}
}

void DualExplorerDocument::logInfo(const QString& message) {
	if (auto context = this->context()) {
		if (auto* controller = context->commandController()) {
			controller->print(QStringLiteral("directory-explorer: %1").arg(message));
		}
	}
}
