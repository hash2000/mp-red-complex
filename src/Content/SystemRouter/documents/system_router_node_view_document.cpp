#include "Content/SystemRouter/documents/system_router_node_view_document.h"
#include "Content/SystemRouter/models/system_router_script.h"
#include "Content/SystemRouter/services/system_router_service.h"
#include "Content/SystemRouter/widgets/system_router_node_view_widget.h"
#include "Content/SystemRouter/widgets/system_router_script_dialog.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_option.h"
#include "Libs/EngineAbstractions/services/services_registry.h"
#include "Libs/DocumentsUI/themes/reading_layout_theme.h"
#include "Libs/Resources/resources.h"

#include <QFontDatabase>
#include <QPlainTextEdit>
#include <QTimer>
#include <QVBoxLayout>

namespace {
const QString kNodeIdVariable = QStringLiteral("nodeId");
/// Режим документа: false — просмотр, true — редактирование параметров.
const QString kEditVariable = QStringLiteral("edit");
}

class SystemRouterNodeViewDocument::Private {
public:
	explicit Private(SystemRouterNodeViewDocument* parent)
		: q(parent) {
	}

	SystemRouterNodeViewDocument* q;
	SystemRouterService* service = nullptr;
	QVariant nodeId;
	bool editMode = false;
	SystemRouterNodeViewWidget* view = nullptr;
	/// Заголовок, который документ сгенерировал сам: если пользователь
	/// переименовал вкладку, его значение не перезаписывается.
	QString generatedTitle;
	/// Перечитывание по сигналу сервиса отложено: сигнал приходит из середины
	/// правки параметра, когда кнопка, открывшая диалог, ещё обрабатывает
	/// событие. Немедленная перестройка удалила бы её прямо в обработчике.
	bool reloadPending = false;

	void setupUi();
	void applyTheme();
	void loadNode();
	void updateTitle();
	/// Применить режим к виджету и переменной контекста (виджет уже
	/// переключён или переключается отдельно).
	void applyEditMode();
	/// Перечитать узел после завершения текущей операции.
	void scheduleReload();
	/// Показать диалог запуска команд узла (кнопка в заголовке).
	void launchNodeCommands(const TreeNodePtr& node);
	/// Запустить одну команду-параметр без диалога.
	void launchNodeCommand(const TreeNodePtr& node, const QString& propertyName);
	void reportWarning(const QString& message);
};

void SystemRouterNodeViewDocument::Private::setupUi() {
	auto* layout = new QVBoxLayout(q);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);

	view = new SystemRouterNodeViewWidget(service, q);
	layout->addWidget(view);

	QObject::connect(view, &SystemRouterNodeViewWidget::errorOccurred, q,
		[this](const QString& message) {
			reportWarning(message);
		});
	QObject::connect(view, &SystemRouterNodeViewWidget::runCommandsRequested, q,
		[this](const TreeNodePtr& node) {
			launchNodeCommands(node);
		});
	QObject::connect(view, &SystemRouterNodeViewWidget::runCommandRequested, q,
		[this](const TreeNodePtr& node, const QString& propertyName) {
			launchNodeCommand(node, propertyName);
		});
	// Кнопка в заголовке виджета переключает режим: документ обновляет
	// переменную контекста.
	QObject::connect(view, &SystemRouterNodeViewWidget::editModeChanged, q,
		[this](bool edit) {
			editMode = edit;
			applyEditMode();
		});
}

void SystemRouterNodeViewDocument::Private::applyTheme() {
	if (!view) {
		return;
	}

	// Отступы и ширина колонки чтения — оформление, поэтому они приходят из
	// темы. Без контекста и темы действуют умолчания ReadingLayoutTheme.
	ReadingLayoutTheme theme;
	const auto context = q->context();
	CommandController* controller = context ? context->commandController() : nullptr;
	Resources* resources = controller ? controller->resources() : nullptr;
	if (resources) {
		const auto themeDir = resources->Directories.get(QStringLiteral("path.theme"));
		if (themeDir) {
			theme = ReadingLayoutTheme::loadFromThemeDirectory(themeDir->absolutePath());
		}
	}

	// Подсветка нужна просмотру, чтобы показывать значения mime-типов,
	// которые поддерживает text-editor, в режиме только чтения.
	if (controller) {
		if (auto* services = controller->services()) {
			view->setLanguageService(services->get<LanguageService>());
		}
	}

	// Ширина табуляции — системный параметр текстовых документов: просмотр
	// должен показывать отступы так же, как редактор значения
	// (PagedTextDocument берёт то же значение в applyTextDefaults()).
	// Контекст документа читает переменную глобального контекста (Lazy).
	int tabSpaces = SystemOptions::kDocumentsTextTabSpacesDefault;
	if (context) {
		tabSpaces = qMax(1, context->variable(
			QString::fromLatin1(SystemOptions::kDocumentsTextTabSpaces),
			SystemOptions::kDocumentsTextTabSpacesDefault).toInt());
	}
	view->setTabSpaces(tabSpaces);

	view->setContentMargins(theme.contentMargins());
	view->setContentMaxWidth(theme.contentMaxWidth());
}

void SystemRouterNodeViewDocument::Private::loadNode() {
	if (view) {
		view->setEditMode(editMode);
		view->setNodeId(nodeId);
	}

	updateTitle();
}

void SystemRouterNodeViewDocument::Private::scheduleReload() {
	if (reloadPending) {
		return;
	}

	reloadPending = true;
	QTimer::singleShot(0, q, [this]() {
		reloadPending = false;
		loadNode();
	});
}

void SystemRouterNodeViewDocument::Private::applyEditMode() {
	if (view && view->isEditMode() != editMode) {
		view->setEditMode(editMode);
	}

	if (q->context()) {
		q->setVariable(kEditVariable, editMode);
	}

}

void SystemRouterNodeViewDocument::Private::launchNodeCommands(const TreeNodePtr& node) {
	if (!node) {
		return;
	}

	const auto previews = SystemRouterScript::forNode(node);
	if (previews.isEmpty()) {
		reportWarning(SystemRouterNodeViewDocument::tr("У узла нет команд"));
		return;
	}

	SystemRouterScriptDialog dialog(previews, q);
	const int result = dialog.exec();
	if (result == SystemRouterScriptDialog::ViewResult) {
		q->refresh();
		return;
	}

	if (result == QDialog::Accepted) {
		auto* controller = q->context() ? q->context()->commandController() : nullptr;
		SystemRouterScript::execute(node, dialog.selectedPreview(), q->context(), controller);
	}
}

void SystemRouterNodeViewDocument::Private::launchNodeCommand(const TreeNodePtr& node,
	const QString& propertyName) {
	if (!node) {
		return;
	}

	const auto previews = SystemRouterScript::forNode(node);
	for (const auto& preview : previews) {
		if (preview.propertyName != propertyName) {
			continue;
		}

		auto* controller = q->context() ? q->context()->commandController() : nullptr;
		SystemRouterScript::execute(node, preview, q->context(), controller);
		return;
	}

	reportWarning(SystemRouterNodeViewDocument::tr("Команда не найдена: %1")
		.arg(propertyName));
}

void SystemRouterNodeViewDocument::Private::updateTitle() {
	const auto node = view ? view->node() : nullptr;
	if (!node) {
		return;
	}

	// Заголовок хранит только имя узла: маркер modified добавляется во вкладку
	// централизованно, а режим редактирования хранится в переменной `edit`.
	const auto title = node->name();
	if (title == q->title()) {
		generatedTitle = title;
		return;
	}

	// Вкладку могли переименовать вручную: тогда заголовок не трогаем.
	if (!q->title().isEmpty() && q->title() != generatedTitle) {
		return;
	}

	q->setTitle(title);
	generatedTitle = title;
}

void SystemRouterNodeViewDocument::Private::reportWarning(const QString& message) {
	if (auto* controller = q->context() ? q->context()->commandController() : nullptr) {
		controller->printWarning(message);
	}

	emit q->errorOccurred(message);
}

SystemRouterNodeViewDocument::SystemRouterNodeViewDocument(SystemRouterService* service,
	const QVariant& nodeId, QWidget* parent, bool editMode)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>(this)) {
	d->service = service;
	d->nodeId = nodeId;
	d->editMode = editMode;

	setObjectName(QStringLiteral("SystemRouterNodeViewDocument"));
	setGlyph(QStringLiteral("🔍"));
	// Заголовок по умолчанию — для документа без узла; у вкладки с узлом
	// заголовком становится имя узла.
	setTitle(tr("Просмотр узла"));
	d->generatedTitle = title();

	d->setupUi();
	d->loadNode();

	// Узел мог измениться в документе свойств: просмотр обновляется по
	// сигналу сервиса. Перечитывание откладывается до конца текущей правки,
	// чтобы не удалять виджет, из обработчика которого пришёл сигнал.
	// Скрытая связь с this снимается вместе с документом.
	if (service) {
		connect(service, &SystemRouterService::itemChanged, this, [this](const QVariant& id) {
			if (!d->nodeId.isValid() || id != d->nodeId) {
				return;
			}

			d->scheduleReload();
		});
	}
}

SystemRouterNodeViewDocument::~SystemRouterNodeViewDocument() = default;

QVariant SystemRouterNodeViewDocument::nodeId() const {
	return d->nodeId;
}

TreeNodePtr SystemRouterNodeViewDocument::node() const {
	return d->view ? d->view->node() : nullptr;
}

SystemRouterNodeViewWidget* SystemRouterNodeViewDocument::view() const {
	return d->view;
}

void SystemRouterNodeViewDocument::setEditMode(bool edit) {
	if (d->editMode == edit && (!d->view || d->view->isEditMode() == edit)) {
		return;
	}

	d->editMode = edit;
	d->applyEditMode();
}

bool SystemRouterNodeViewDocument::isEditMode() const {
	return d->editMode;
}

void SystemRouterNodeViewDocument::refresh() {
	d->loadNode();
}

bool SystemRouterNodeViewDocument::save() {
	// Правки параметров сохраняются сразу в сервисе: отдельного сохранения нет.
	return true;
}

void SystemRouterNodeViewDocument::onGlobalTextFontChanged(int fontSize,
	const QString& fontFamily, bool initial) {
	DocumentWidget::onGlobalTextFontChanged(fontSize, fontFamily, initial);
	if (!d->view) {
		return;
	}

	const QFont fixedFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
	const auto editors = d->view->findChildren<QPlainTextEdit*>(
		QStringLiteral("SystemRouterNodeViewValue"));
	for (auto* editor : editors) {
		QFont font = editor->font();
		font.setFamily(fontFamily.isEmpty()
			? (initial ? font.family() : fixedFont.family()) : fontFamily);
		font.setPointSize(fontSize > 0 ? fontSize
			: (initial ? font.pointSize() : fixedFont.pointSize()));
		editor->setFont(font);
	}
}

void SystemRouterNodeViewDocument::onContextAttached() {
	d->applyTheme();

	if (!d->service) {
		return;
	}

	if (hasVariable(kEditVariable)) {
		d->editMode = variable(kEditVariable).toBool();
	}

	bool reloaded = false;
	if (hasVariable(kNodeIdVariable)) {
		const auto id = variable(kNodeIdVariable);
		if (id.isValid() && !id.isNull() && id != d->nodeId) {
			d->nodeId = id;
			reloaded = true;
		}
	}
	else if (d->nodeId.isValid() && !d->nodeId.isNull()) {
		setVariable(kNodeIdVariable, d->nodeId);
	}

	if (reloaded) {
		d->loadNode();
	}
	else {
		d->applyEditMode();
	}

	if (!hasVariable(kEditVariable)) {
		setVariable(kEditVariable, d->editMode);
	}
}
