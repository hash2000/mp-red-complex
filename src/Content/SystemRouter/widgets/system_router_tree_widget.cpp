#include "Content/SystemRouter/widgets/system_router_tree_widget.h"
#include "Content/SystemRouter/models/system_router_mime.h"
#include "Content/SystemRouter/services/system_router_service.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_view.h"

#include <QAction>
#include <QMenu>

namespace {
bool hasCommand(const TreeNodePtr& node) {
	if (!node) {
		return false;
	}

	const auto properties = node->properties();
	for (auto it = properties.constBegin(); it != properties.constEnd(); it++) {
		for (const auto& raw : node->propertyMimeTypes(it.key())) {
			if (raw.trimmed().compare(QLatin1String(SystemRouterMime::kCommand),
				Qt::CaseInsensitive) == 0) {
				return true;
			}
		}
	}

	return false;
}
}

class SystemRouterTreeWidget::Private {
public:
	explicit Private(SystemRouterTreeWidget* parent)
		: q(parent) {
	}

	SystemRouterTreeWidget* q;
	SystemRouterService* service = nullptr;
};

SystemRouterTreeWidget::SystemRouterTreeWidget(SystemRouterService* service, QWidget* parent)
	: LazyTreeWidget(service ? service->dataProvider() : nullptr, parent)
	, d(std::make_unique<Private>(this)) {
	d->service = service;
	setObjectName(QStringLiteral("SystemRouterTreeWidget"));
	// Двойной щелчок обрабатывает документ (просмотр или разворачивание),
	// поэтому стандартное раскрытие дерева отключаем.
	treeView()->setExpandsOnDoubleClick(false);
}

SystemRouterTreeWidget::~SystemRouterTreeWidget() = default;

SystemRouterService* SystemRouterTreeWidget::service() const {
	return d->service;
}

void SystemRouterTreeWidget::extendContextMenu(QMenu& menu, const TreeNodePtr& node) {
	if (!node) {
		return;
	}

	menu.addSeparator();
	if (hasCommand(node)) {
		QAction* run = menu.addAction(tr("Запустить…"));
		run->setToolTip(tr("Выбрать и запустить команду узла"));
		connect(run, &QAction::triggered, this, [this, node] {
			emit runRequested(node);
		});
		menu.addSeparator();
	}

	QAction* view = menu.addAction(tr("Просмотр…"));
	view->setToolTip(tr("Показать параметры узла без возможности редактирования"));
	connect(view, &QAction::triggered, this, [this, node] {
		emit viewRequested(node);
	});

	QAction* properties = menu.addAction(tr("Свойства…"));
	connect(properties, &QAction::triggered, this, [this, node] {
		emit propertiesRequested(node);
	});
}
