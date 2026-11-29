#include "Content/DirectoryExplorerModule/documents/dual_explorer_document.h"
#include "Content/DirectoryExplorerModule/services/directory_explorer_service.h"
#include "Content/DirectoryExplorerModule/widgets/bread_crumbs_tree.h"
#include "Content/DirectoryExplorerModule/widgets/dual_explorer_panel.h"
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
#include <QUuid>
#include <QUrl>
#include <QVBoxLayout>

#include <functional>

namespace {

const QString kLeftAddress = QStringLiteral("leftAddress");
const QString kRightAddress = QStringLiteral("rightAddress");
const QString kActivePanel = QStringLiteral("activePanel");
const QString kActiveAddress = QStringLiteral("activeAddress");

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
	int active = 0;
	DocumentRibbon* ribbon = nullptr;
	bool applyingContext = false;

	DualExplorerPanel* panel(int index) const {
		return index >= 0 && index < 2 ? panels[index] : nullptr;
	}
};

DualExplorerDocument::DualExplorerDocument(DirectoryExplorerService* service, QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	d->service = service;

	setGlyph(QStringLiteral("🗂"));
	setTitle(tr("Проводник"));

	auto* splitter = new QSplitter(Qt::Horizontal, this);
	splitter->setObjectName(QStringLiteral("DualExplorerSplitter"));
	splitter->setChildrenCollapsible(false);

	for (int index = 0; index < 2; index++) {
		d->panels[index] = new DualExplorerPanel(service, splitter);
		d->panels[index]->setProperty("panelSide", index == 0
			? QStringLiteral("left") : QStringLiteral("right"));
		d->panels[index]->setAccessibleName(index == 0
			? tr("Левая панель") : tr("Правая панель"));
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

	for (int index = 0; index < 2; index++) {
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
		connect(panel, &DualExplorerPanel::errorOccurred, this,
			[this](const QString& message) { logError(message); });
		connect(panel, &DualExplorerPanel::selectionChanged, this,
			[this] { emit propertiesChanged(); });
		connect(panel, &DualExplorerPanel::panelSwitchRequested, this,
			[this](bool) { switchPanel(); });
	}

	setActivePanel(0, false);

	if (d->service) {
		const auto home = d->service->home();
		d->panels[0]->navigateTo(home);
		d->panels[1]->navigateTo(home);
	}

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
	auto* panelGroup = d->ribbon->addGroup(tr("Панель"));
	auto* fileGroup = d->ribbon->addGroup(tr("Файлы"));

	auto addAction = [this](QHBoxLayout* group, const QString& label,
		const QString& tooltip, const std::function<void()>& action) {
		auto* button = d->ribbon->addButton(group, label, tooltip);
		if (button) {
			connect(button, &RibbonButton::clicked, this, action);
		}
		return button;
	};

	addAction(panelGroup, QStringLiteral("⟳"),
		tr("Обновить — перечитать текущий каталог (Ctrl+R)"),
		[this] { if (auto* panel = activePanel()) { panel->refresh(); } });
	addAction(panelGroup, QStringLiteral("↑"),
		tr("Вверх — подняться на уровень выше (Backspace)"),
		[this] { goUp(); });
	addAction(panelGroup, QStringLiteral("⌂"),
		tr("Домой — перейти в домашний каталог"),
		[this] { goHome(); });
	addAction(panelGroup, QStringLiteral("⌖"),
		tr("Адрес — изменить адрес вручную (Ctrl+L)"),
		[this] { focusAddress(); });
	addAction(panelGroup, QStringLiteral("⇄"),
		tr("Панель — переключить активную панель (Tab)"),
		[this] { switchPanel(); });

	addAction(fileGroup, QStringLiteral("👁"),
		tr("Просмотр — открыть файл для просмотра (F3)"),
		[this] { viewCurrent(); });
	addAction(fileGroup, QStringLiteral("✎"),
		tr("Правка — открыть файл в редакторе (F4)"),
		[this] { editCurrent(); });
	addAction(fileGroup, QStringLiteral("⧉"),
		tr("Копировать — скопировать в другую панель (F5)"),
		[this] { copySelection(); });
	addAction(fileGroup, QStringLiteral("↦"),
		tr("Переместить — переместить в другую панель (F6)"),
		[this] { moveSelection(); });
	addAction(fileGroup, QStringLiteral("📁"),
		tr("Новая папка — создать каталог (F7)"),
		[this] { makeDirectory(); });
	addAction(fileGroup, QStringLiteral("🏷"),
		tr("Переименовать — переименовать элемент (F2)"),
		[this] { renameCurrent(); });
	addAction(fileGroup, QStringLiteral("🗑"),
		tr("Удалить — удалить выбранные элементы (F8)"),
		[this] { removeSelection(); });
}

void DualExplorerDocument::createShortcuts() {
	auto add = [this](const QString& key, const std::function<void()>& action) {
		auto* shortcut = new QShortcut(QKeySequence(key), this);
		shortcut->setContext(Qt::WidgetWithChildrenShortcut);
		connect(shortcut, &QShortcut::activated, this, action);
	};

	add(QStringLiteral("F2"), [this] { renameCurrent(); });
	add(QStringLiteral("F3"), [this] { viewCurrent(); });
	add(QStringLiteral("F4"), [this] { editCurrent(); });
	add(QStringLiteral("F5"), [this] { copySelection(); });
	add(QStringLiteral("F6"), [this] { moveSelection(); });
	add(QStringLiteral("F7"), [this] { makeDirectory(); });
	add(QStringLiteral("F8"), [this] { removeSelection(); });
	add(QStringLiteral("Ctrl+R"), [this] { if (auto* panel = activePanel()) { panel->refresh(); } });
	add(QStringLiteral("Ctrl+H"), [this] { toggleHidden(); });
	add(QStringLiteral("Ctrl+L"), [this] { focusAddress(); });
	add(QStringLiteral("Alt+Left"), [this] { goUp(); });
}

DualExplorerPanel* DualExplorerDocument::leftPanel() const {
	return d->panels[0];
}

DualExplorerPanel* DualExplorerDocument::rightPanel() const {
	return d->panels[1];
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

void DualExplorerDocument::setActivePanel(int index, bool focus) {
	if (!d->panel(index)) {
		return;
	}

	const bool changed = d->active != index;
	d->active = index;

	for (int panelIndex = 0; panelIndex < 2; panelIndex++) {
		if (d->panels[panelIndex]) {
			d->panels[panelIndex]->setActive(panelIndex == d->active);
		}
	}

	if (focus && activePanel()) {
		activePanel()->focusTree();
	}

	updateContextVariables();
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
		d->panel(d->active == 0 ? 1 : 0)->refresh();
		logSuccess(tr("Удалено элементов: %1").arg(removed));
	}
}

void DualExplorerDocument::viewCurrent() {
	auto* panel = activePanel();
	if (!panel) {
		return;
	}

	const auto node = panel->tree()->currentNode();
	if (!node) {
		logError(tr("Не выбран файл для просмотра"));
		return;
	}

	if (isDirectoryNode(node)) {
		logError(tr("Для просмотра нужен файл, а не папка"));
		return;
	}

	openFileInEditor(node);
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
		{ QStringLiteral("target"), QStringLiteral("code-editor") },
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

	auto* leftLabel = new QLabel(editor);
	leftLabel->setWordWrap(true);
	leftLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
	auto* rightLabel = new QLabel(editor);
	rightLabel->setWordWrap(true);
	rightLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
	auto* activeLabel = new QLabel(editor);
	activeLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

	auto describe = [this](int index) -> QString {
		const auto* target = d->panel(index);
		if (!target || !target->currentAddress().isValid()) {
			return tr("не задан");
		}
		return target->currentAddress().toString();
	};

	auto updateLabels = [this, leftLabel, rightLabel, activeLabel, describe] {
		leftLabel->setText(describe(0));
		rightLabel->setText(describe(1));
		activeLabel->setText(d->active == 0 ? tr("левая") : tr("правая"));
	};
	updateLabels();

	connect(d->panels[0], &DualExplorerPanel::addressChanged, leftLabel,
		[updateLabels](const DirectoryAddress&) { updateLabels(); });
	connect(d->panels[1], &DualExplorerPanel::addressChanged, rightLabel,
		[updateLabels](const DirectoryAddress&) { updateLabels(); });
	connect(this, &DualExplorerDocument::activePanelChanged, activeLabel,
		[updateLabels](int) { updateLabels(); });

	form->addRow(tr("Левая панель:"), leftLabel);
	form->addRow(tr("Правая панель:"), rightLabel);
	form->addRow(tr("Активная:"), activeLabel);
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
	properties->setProperties({ hidden });

	connect(properties, &PropertiesListWidget::propertyChanged, this,
		[this](const QString& id, const QVariant& value) {
			if (id != QLatin1String("showHidden")) {
				return;
			}

			if (auto* panel = activePanel()) {
				panel->setShowHidden(value.toBool());
			}
		});

	view.editor = properties;
	return { view };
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

	QMenu menu(this);
	const auto addAction = [&menu](const QString& text, bool enabled) {
		auto* action = menu.addAction(text);
		action->setEnabled(enabled);
		return action;
	};

	auto* viewAction = addAction(tr("Просмотр (F3)"), singleFile);
	auto* editAction = addAction(tr("Правка (F4)"), singleFile);
	auto* copyAction = addAction(tr("Копировать в другую панель (F5)"), hasNodes);
	auto* moveAction = addAction(tr("Переместить в другую панель (F6)"), hasNodes);
	auto* newFolderAction = addAction(tr("Новая папка (F7)"), true);
	auto* renameAction = addAction(tr("Переименовать (F2)"), single);
	auto* removeAction = addAction(tr("Удалить (F8)"), hasNodes);

	menu.addSeparator();
	auto* copyPathAction = addAction(tr("Копировать путь"), hasNodes);
	auto* copyNameAction = addAction(tr("Копировать имя файла"), singleFile);
	auto* clipboardCopyAction = addAction(tr("Копировать"), hasLocalNodes);
	auto* pasteAction = addAction(tr("Вставить"), hasClipboardFiles);

	menu.addSeparator();
	auto* propertiesAction = addAction(tr("Свойства"), true);

	connect(viewAction, &QAction::triggered, this, &DualExplorerDocument::viewCurrent);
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

	auto* mime = new QMimeData;
	mime->setUrls(urls);
	mime->setText(paths.join(QLatin1Char('\n')));
	clipboard->setMimeData(mime);
	logSuccess(tr("Скопировано в буфер обмена: %1").arg(nodes.size()));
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
		QStringLiteral("address"), QStringLiteral("glyph"),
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
	if (!d->service) {
		return;
	}

	const auto leftText = hasVariable(kLeftAddress)
		? variable(kLeftAddress).toString() : QString();
	const auto rightText = hasVariable(kRightAddress)
		? variable(kRightAddress).toString() : QString();
	const bool rightActive = hasVariable(kActivePanel)
		&& variable(kActivePanel).toString().compare(QLatin1String("right"),
			Qt::CaseInsensitive) == 0;

	{
		ContextGuard guard(d->applyingContext);

		const auto home = d->service->home();
		if (leftText.isEmpty() || !d->panels[0]->navigateTo(leftText)) {
			d->panels[0]->navigateTo(home);
		}
		if (rightText.isEmpty() || !d->panels[1]->navigateTo(rightText)) {
			d->panels[1]->navigateTo(home);
		}

		setActivePanel(rightActive ? 1 : 0, false);
	}

	updateContextVariables();
}

void DualExplorerDocument::applyDocumentVariable(const QString& name,
	const QVariant& value) {
	if (d->applyingContext) {
		return;
	}

	if (name == kLeftAddress || name == kRightAddress) {
		const int index = name == kLeftAddress ? 0 : 1;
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
			setDocumentVariable(kActiveAddress, canonical);
		}
		return;
	}

	if (name == kActivePanel) {
		const bool right = value.toString().compare(QLatin1String("right"),
			Qt::CaseInsensitive) == 0;
		setActivePanel(right ? 1 : 0, false);
	}
}

void DualExplorerDocument::updateContextVariables() {
	if (d->applyingContext || !context()) {
		return;
	}

	ContextGuard guard(d->applyingContext);

	const auto* left = d->panel(0);
	const auto* right = d->panel(1);
	if (left && left->currentAddress().isValid()) {
		setDocumentVariable(kLeftAddress, left->currentAddress().toString());
	}
	if (right && right->currentAddress().isValid()) {
		setDocumentVariable(kRightAddress, right->currentAddress().toString());
	}

	setDocumentVariable(kActivePanel, d->active == 0
		? QStringLiteral("left") : QStringLiteral("right"));

	const auto* active = activePanel();
	if (active && active->currentAddress().isValid()) {
		setDocumentVariable(kActiveAddress, active->currentAddress().toString());
	}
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
