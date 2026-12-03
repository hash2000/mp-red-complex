#include "Content/DirectoryExplorerModule/documents/dual_explorer_document.h"
#include "Content/DirectoryExplorerModule/services/directory_explorer_service.h"
#include "Content/DirectoryExplorerModule/widgets/bread_crumbs_tree.h"
#include "Content/DirectoryExplorerModule/widgets/dual_explorer_panel.h"
#include "Content/DirectoryExplorerModule/widgets/explorer_columns_editor.h"
#include "Libs/BaseWidgets/ribbon/document_ribbon.h"
#include "Libs/BaseWidgets/ribbon/ribbon_button.h"
#include "Libs/BaseWidgets/properties/properties_list_widget.h"
#include "Libs/BaseWidgets/tree_view/drill_down/drill_down_tree.h"
#include "Libs/BaseWidgets/tree_view/drill_down/i_drill_down_tree_data_provider.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/command_controller.h"
#include "Libs/Engine/ui/main_window.h"

#include <QAction>
#include <QClipboard>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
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
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QShortcut>
#include <QSplitter>
#include <QThread>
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
const QString kLeftLocation = QStringLiteral("location.left");
const QString kRightLocation = QStringLiteral("location.right");
const QString kActivePanel = QStringLiteral("panel.active");
const QString kColumns = QStringLiteral("columns");
const QString kPanelAliases = QStringLiteral("panel.aliases");
const QString kPanelAlias = QStringLiteral("panel.alias");
const QString kHistoryDepth = QStringLiteral("history.depth");
/// Второе имя `location`: документ находится и по `path`.
const QString kPathAlias = QStringLiteral("path");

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

} // namespace

struct DualExplorerDocument::Private {
	DualExplorerDocument* q = nullptr;
	DirectoryExplorerService* service = nullptr;
	DualExplorerPanel* panels[2] = { nullptr, nullptr };
	int panelCount = 2;
	int active = 0;
	DocumentRibbon* ribbon = nullptr;
	ExplorerColumnsEditor* columnsEditor = nullptr;
	QList<DrillDownColumn> columns;
	int historyDepth = 50;
	RibbonButton* backButton = nullptr;
	RibbonButton* forwardButton = nullptr;
	bool applyingContext = false;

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

	for (int index = 0; index < d->panelCount; index++) {
		auto* panel = d->panels[index];
		connect(panel, &DualExplorerPanel::activeRequested, this,
			[this, index] { setActivePanel(index, false); });
		connect(panel, &DualExplorerPanel::addressChanged, this,
			[this](const DirectoryAddress&) {
				updateContextVariables();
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
	QHBoxLayout* panelsGroup = d->panelCount > 1
		? d->ribbon->addGroup(tr("Панели")) : nullptr;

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
		tr("Адрес — изменить адрес вручную (Ctrl+L)"),
		[this] { focusAddress(); });
	if (d->panelCount > 1) {
		addAction(navigationGroup, QStringLiteral("⇄"),
			tr("Панель — переключить активную панель (Tab)"),
			[this] { switchPanel(); });
	}

	addAction(actionsGroup, QStringLiteral("✎"),
		tr("Редактировать — открыть файл в редакторе (F4)"),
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
		tr("Копировать — скопировать в буфер обмена (F5)"),
		[this] { copyToSystemClipboard(); });
	addAction(actionsGroup, QStringLiteral("📋"),
		tr("Вставить — вставить из буфера обмена"),
		[this] { pasteFromSystemClipboard(); });

	if (panelsGroup) {
		addAction(panelsGroup, QStringLiteral("↦"),
			tr("Переместить в другую панель (F6)"),
			[this] { moveSelection(); });
		addAction(panelsGroup, QStringLiteral("⇉"),
			tr("Копировать в другую панель (Shift+F5)"),
			[this] { copySelection(); });
	}
}

void DualExplorerDocument::createShortcuts() {
	auto add = [this](const QString& key, const std::function<void()>& action) {
		auto* shortcut = new QShortcut(QKeySequence(key), this);
		shortcut->setContext(Qt::WidgetWithChildrenShortcut);
		connect(shortcut, &QShortcut::activated, this, action);
	};

	add(QStringLiteral("F2"), [this] { renameCurrent(); });
	add(QStringLiteral("F3"), [this] { editCurrent(); });
	add(QStringLiteral("F4"), [this] { editCurrent(); });
	add(QStringLiteral("F5"), [this] { copyToSystemClipboard(); });
	add(QStringLiteral("Shift+F5"), [this] { copySelection(); });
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

void DualExplorerDocument::copySelection() {
	const QList<TreeNodePtr> nodes = operationNodes(d->active);
	if (nodes.isEmpty()) {
		logError(tr("Не выбран элемент для копирования"));
		return;
	}

	auto* targetPanel = d->panel(d->active == 0 ? 1 : 0);
	if (!targetPanel || !d->service) {
		logError(tr("Целевая панель недоступна"));
		return;
	}

	const auto targetDirectory = targetPanel->currentAddress();
	if (!targetDirectory.isValid()) {
		logError(tr("Не задан каталог целевой панели"));
		return;
	}

	bool overwrite = false;
	bool asked = false;
	int copied = 0;

	for (const auto& node : nodes) {
		const auto source = nodeAddress(node);
		if (!source) {
			continue;
		}

		QString error;
		while (true) {
			if (d->service->copy(*source, targetDirectory, overwrite, error)) {
				copied++;
				break;
			}

			if (!asked && error.contains(tr("уже существует"), Qt::CaseInsensitive)) {
				const auto answer = QMessageBox::question(this, tr("Копирование"),
					tr("Элемент «%1» уже существует в «%2».\nПерезаписать?")
						.arg(node->name(), targetDirectory.displayPath()),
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

	if (copied > 0) {
		targetPanel->refresh();
		logSuccess(tr("Скопировано элементов: %1 (%2)")
			.arg(copied)
			.arg(describeNodes(nodes)));
	}
}

void DualExplorerDocument::moveSelection() {
	const QList<TreeNodePtr> nodes = operationNodes(d->active);
	if (nodes.isEmpty()) {
		logError(tr("Не выбран элемент для перемещения"));
		return;
	}

	const int sourceIndex = d->active;
	auto* sourcePanel = d->panel(sourceIndex);
	auto* targetPanel = d->panel(sourceIndex == 0 ? 1 : 0);
	if (!sourcePanel || !targetPanel || !d->service) {
		logError(tr("Панели недоступны"));
		return;
	}

	const auto targetDirectory = targetPanel->currentAddress();
	if (!targetDirectory.isValid()) {
		logError(tr("Не задан каталог целевой панели"));
		return;
	}

	bool overwrite = false;
	bool asked = false;
	int moved = 0;

	for (const auto& node : nodes) {
		const auto source = nodeAddress(node);
		if (!source) {
			continue;
		}

		QString error;
		while (true) {
			if (d->service->move(*source, targetDirectory, overwrite, error)) {
				moved++;
				break;
			}

			if (!asked && error.contains(tr("уже существует"), Qt::CaseInsensitive)) {
				const auto answer = QMessageBox::question(this, tr("Перемещение"),
					tr("Элемент «%1» уже существует в «%2».\nПерезаписать?")
						.arg(node->name(), targetDirectory.displayPath()),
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

	if (moved > 0) {
		sourcePanel->refresh();
		targetPanel->refresh();
		logSuccess(tr("Перемещено элементов: %1 (%2)")
			.arg(moved)
			.arg(describeNodes(nodes)));
	}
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

	const auto answer = QMessageBox::question(this, tr("Удаление"),
		tr("Удалить элементы (%1)?\n%2")
			.arg(nodes.size())
			.arg(describeNodes(nodes)),
		QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
	if (answer != QMessageBox::Yes) {
		return;
	}

	auto* panel = activePanel();
	if (!panel || !d->service) {
		return;
	}

	int removed = 0;
	for (const auto& node : nodes) {
		const auto address = nodeAddress(node);
		if (!address) {
			continue;
		}

		QString error;
		if (d->service->remove(*address, error)) {
			removed++;
		}
		else {
			logError(error);
		}
	}

	if (removed > 0) {
		panel->refresh();
		if (auto* other = d->panel(d->active == 0 ? 1 : 0)) {
			other->refresh();
		}
		logSuccess(tr("Удалено элементов: %1").arg(removed));
	}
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

void DualExplorerDocument::openNode(const TreeNodePtr& node) {
	if (!node || isDirectoryNode(node)) {
		return;
	}

	openFileInEditor(node);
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
		auto* controller = context ? context->commandController() : nullptr;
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

	return { view, columns };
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
	auto* copyAction = addAction(tr("Копировать в другую панель (Shift+F5)"),
		hasNodes && hasOtherPanel);
	auto* moveAction = addAction(tr("Переместить в другую панель (F6)"),
		hasNodes && hasOtherPanel);
	auto* newFolderAction = addAction(tr("Новая папка (F7)"), true);
	auto* renameAction = addAction(tr("Переименовать (F2)"), single);
	auto* removeAction = addAction(tr("Удалить (F8)"), hasNodes);

	menu.addSeparator();
	auto* copyPathAction = addAction(tr("Копировать путь"), hasNodes);
	auto* copyNameAction = addAction(tr("Копировать имя файла"), singleFile);
	auto* clipboardCopyAction = addAction(tr("Копировать в буфер обмена (F5)"), hasLocalNodes);
	auto* pasteAction = addAction(tr("Вставить из буфера обмена"), hasClipboardFiles);

	menu.addSeparator();
	auto* propertiesAction = addAction(tr("Свойства"), true);

	connect(editAction, &QAction::triggered, this, &DualExplorerDocument::editCurrent);
	connect(copyAction, &QAction::triggered, this, &DualExplorerDocument::copySelection);
	connect(moveAction, &QAction::triggered, this, &DualExplorerDocument::moveSelection);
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

	QList<QUrl> urls;
	QStringList paths;
	for (const auto& node : nodes) {
		const auto address = nodeAddress(node);
		if (!address || address->nativePath().isEmpty()) {
			continue;
		}

		const auto path = address->nativePath();
		paths.append(path);
		urls.append(QUrl::fromLocalFile(path));
	}

	if (urls.isEmpty()) {
		logError(tr("Нет локальных файлов для копирования"));
		return;
	}

	auto* clipboard = QGuiApplication::clipboard();
	if (!clipboard) {
		logError(tr("Буфер обмена недоступен"));
		return;
	}

	// Windows иногда ненадолго удерживает буфер обмена другим процессом.
	// Пробуем несколько раз, не блокируя интерфейс надолго.
	for (int attempt = 0; attempt < 5; attempt++) {
		auto* mime = new QMimeData;
		mime->setUrls(urls);
		mime->setText(paths.join(QLatin1Char('\n')));
		clipboard->setMimeData(mime);
		if (clipboard->mimeData() && clipboard->mimeData()->hasUrls()) {
			logSuccess(tr("Скопировано в буфер обмена: %1").arg(nodes.size()));
			return;
		}

		QCoreApplication::processEvents(QEventLoop::AllEvents, 30);
		QThread::msleep(20);
	}

	logError(tr("Не удалось записать файлы в буфер обмена"));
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

	bool overwrite = false;
	bool asked = false;
	int copied = 0;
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
			if (d->service->copy(source, targetDirectory, overwrite, error)) {
				copied++;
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

	if (copied > 0) {
		panel->refresh();
		logSuccess(tr("Вставлено элементов: %1").arg(copied));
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
	}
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

	// `location` — каталог активной панели: он же подсказка вкладки. Имя
	// вкладки — последний каталог пути (корень подписывается своим путём).
	const auto* active = activePanel();
	if (active && active->currentAddress().isValid()) {
		const auto address = active->currentAddress();
		setDocumentVariable(kLocation, address.toString());
		const auto name = address.fileName();
		setTitle(name.isEmpty() ? address.displayPath() : name);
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
