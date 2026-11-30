#include "Content/DirectoryExplorerModule/widgets/dual_explorer_panel.h"
#include "Content/DirectoryExplorerModule/data_providers/directory_tree_data_provider.h"
#include "Content/DirectoryExplorerModule/services/directory_explorer_service.h"
#include "Content/DirectoryExplorerModule/widgets/bread_crumbs_tree.h"
#include "Libs/BaseWidgets/tree_view/drill_down/drill_down_tree.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QStyle>
#include <QVBoxLayout>

class DualExplorerPanel::Private {
public:
	Private(DualExplorerPanel* parent, DirectoryExplorerService* explorer)
		: q(parent)
		, service(explorer)
		, provider(std::make_unique<DirectoryTreeDataProvider>(explorer)) {
	}

	DualExplorerPanel* q;
	DirectoryExplorerService* service = nullptr;

	std::unique_ptr<DirectoryTreeDataProvider> provider;
	BreadCrumbsTree* breadCrumbs = nullptr;
	DrillDownTree* tree = nullptr;
	QLabel* status = nullptr;
	DirectoryAddress address;
	QString alias;
	bool active = false;

	QList<DirectoryAddress> history;
	int historyIndex = -1;
	int historyDepth = 50;
	bool navigatingHistory = false;
};

DualExplorerPanel::DualExplorerPanel(DirectoryExplorerService* service, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>(this, service)) {
	setObjectName(QStringLiteral("DualExplorerPanel"));
	setProperty("active", false);
	setAttribute(Qt::WA_StyledBackground);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);

	auto* addressRow = new QWidget(this);
	addressRow->setObjectName(QStringLiteral("DualExplorerAddressRow"));
	auto* addressLayout = new QHBoxLayout(addressRow);
	addressLayout->setContentsMargins(0, 0, 0, 0);
	addressLayout->setSpacing(0);

	d->breadCrumbs = new BreadCrumbsTree(service, addressRow);
	d->breadCrumbs->setAccessibleName(tr("Адрес панели"));
	addressLayout->addWidget(d->breadCrumbs, 1);

	d->tree = new DrillDownTree(this);
	d->tree->setDataProvider(d->provider.get());
	d->tree->setObjectName(QStringLiteral("DualExplorerTree"));
	d->tree->setAccessibleName(tr("Содержимое каталога"));

	d->status = new QLabel(this);
	d->status->setObjectName(QStringLiteral("DualExplorerStatus"));
	d->status->setContentsMargins(4, 1, 4, 1);

	layout->addWidget(addressRow, 0);
	layout->addWidget(d->tree, 1);
	layout->addWidget(d->status, 0);

	connect(d->breadCrumbs, &BreadCrumbsTree::addressActivated, this,
		[this](const DirectoryAddress& address) {
			emit activeRequested();
			navigateTo(address);
		});
	connect(d->breadCrumbs, &BreadCrumbsTree::errorOccurred, this,
		&DualExplorerPanel::errorOccurred);
	connect(d->breadCrumbs, &BreadCrumbsTree::panelSwitchRequested, this,
		[this](bool forward) { emit panelSwitchRequested(forward); });

	connect(d->tree, &DrillDownTree::errorOccurred, this,
		&DualExplorerPanel::errorOccurred);
	connect(d->tree, &DrillDownTree::nodeActivated, this,
		&DualExplorerPanel::nodeActivated);
	connect(d->tree, &DrillDownTree::nodeContextMenuRequested, this,
		&DualExplorerPanel::nodeContextMenuRequested);
	connect(d->tree, &DrillDownTree::emptyAreaContextMenuRequested, this,
		&DualExplorerPanel::emptyAreaContextMenuRequested);
	connect(d->tree, &DrillDownTree::levelChanged, this, [this](const TreeNodePtr&) {
		syncFromTree();
	});
	connect(d->tree, &DrillDownTree::currentNodeChanged, this, [this](const TreeNodePtr&) {
		updateStatus();
	});
	if (auto* selection = d->tree->selectionModel()) {
		connect(selection, &QItemSelectionModel::selectionChanged, this,
			[this](const QItemSelection&, const QItemSelection&) {
				updateStatus();
				emit selectionChanged();
			});
	}

	installActivationFilter();
	updateStatus();
}

DualExplorerPanel::~DualExplorerPanel() {
	// Дерево не должно пережить поставщика: при разрушении панели оно
	// остаётся дочерним виджетом и уничтожается позже.
	if (d->tree) {
		d->tree->setDataProvider(nullptr);
	}
}

void DualExplorerPanel::installActivationFilter() {
	installEventFilter(this);
	d->breadCrumbs->installEventFilter(this);
	if (auto* editor = d->breadCrumbs->lineEdit()) {
		editor->installEventFilter(this);
	}
	d->tree->installEventFilter(this);
	d->tree->viewport()->installEventFilter(this);
	if (auto* treeHeader = d->tree->header()) {
		treeHeader->installEventFilter(this);
	}
	if (d->status) {
		d->status->installEventFilter(this);
	}
}

bool DualExplorerPanel::eventFilter(QObject* watched, QEvent* event) {
	if (event) {
		switch (event->type()) {
		case QEvent::MouseButtonPress:
		case QEvent::FocusIn:
			if (!d->active) {
				emit activeRequested();
			}
			break;
		default:
			break;
		}
	}

	return QWidget::eventFilter(watched, event);
}

bool DualExplorerPanel::navigateTo(const DirectoryAddress& address) {
	if (!address.isValid()) {
		emit errorOccurred(tr("Некорректный адрес панели"));
		return false;
	}

	if (!d->tree->navigateTo(address.toString())) {
		return false;
	}

	// levelChanged обновляет адрес и крошки; syncFromTree оставлен как
	// страховка для поставщиков, которые не сообщают об уровне.
	if (d->address != address) {
		syncFromTree();
	}

	applyActiveSelection();
	updateStatus();
	return true;
}

bool DualExplorerPanel::navigateTo(const QString& text) {
	if (!d->service) {
		emit errorOccurred(tr("Сервис проводника недоступен"));
		return false;
	}

	QString error;
	const auto address = d->service->resolve(text, d->address, &error);
	if (!address) {
		emit errorOccurred(error);
		return false;
	}

	return navigateTo(*address);
}

bool DualExplorerPanel::refresh() {
	if (!d->tree->refresh()) {
		return false;
	}

	applyActiveSelection();
	updateStatus();
	return true;
}

bool DualExplorerPanel::goUp() {
	if (!d->tree->navigateUp()) {
		return false;
	}

	syncFromTree();
	applyActiveSelection();
	return true;
}

bool DualExplorerPanel::goHome() {
	if (!d->service) {
		return false;
	}

	return navigateTo(d->service->home());
}

bool DualExplorerPanel::goBack() {
	if (!canGoBack()) {
		return false;
	}

	const int target = d->historyIndex - 1;
	const auto address = d->history.at(target);
	d->navigatingHistory = true;
	const bool navigated = navigateTo(address);
	d->navigatingHistory = false;
	if (!navigated) {
		return false;
	}

	d->historyIndex = target;
	if (d->historyIndex >= 0 && d->historyIndex < d->history.size()) {
		d->history[d->historyIndex] = d->address;
	}
	emit historyChanged();
	return true;
}

bool DualExplorerPanel::goForward() {
	if (!canGoForward()) {
		return false;
	}

	const int target = d->historyIndex + 1;
	const auto address = d->history.at(target);
	d->navigatingHistory = true;
	const bool navigated = navigateTo(address);
	d->navigatingHistory = false;
	if (!navigated) {
		return false;
	}

	d->historyIndex = target;
	if (d->historyIndex >= 0 && d->historyIndex < d->history.size()) {
		d->history[d->historyIndex] = d->address;
	}
	emit historyChanged();
	return true;
}

bool DualExplorerPanel::canGoBack() const {
	return d->historyIndex > 0 && d->historyIndex < d->history.size();
}

bool DualExplorerPanel::canGoForward() const {
	return d->historyIndex >= 0 && d->historyIndex + 1 < d->history.size();
}

void DualExplorerPanel::setHistoryDepth(int depth) {
	const int bounded = qBound(1, depth, 1000);
	if (d->historyDepth == bounded) {
		return;
	}

	d->historyDepth = bounded;
	trimHistory();
	emit historyChanged();
}

int DualExplorerPanel::historyDepth() const {
	return d->historyDepth;
}

void DualExplorerPanel::recordAddressInHistory(const DirectoryAddress& address) {
	if (!address.isValid()) {
		return;
	}

	if (d->history.isEmpty()) {
		d->history.append(address);
		d->historyIndex = 0;
		trimHistory();
		return;
	}

	if (d->historyIndex < 0 || d->historyIndex >= d->history.size()) {
		d->historyIndex = d->history.size() - 1;
	}

	// Новый переход после «Назад» отрезает ветку вперёд.
	while (d->history.size() > d->historyIndex + 1) {
		d->history.removeLast();
	}
	if (d->history.at(d->historyIndex) == address) {
		return;
	}

	d->history.append(address);
	d->historyIndex = d->history.size() - 1;
	trimHistory();
}

void DualExplorerPanel::trimHistory() {
	if (d->historyDepth < 1) {
		d->historyDepth = 1;
	}

	const int excess = d->history.size() - d->historyDepth;
	if (excess > 0) {
		for (int index = 0; index < excess; index++) {
			d->history.removeFirst();
		}
		d->historyIndex -= excess;
	}

	if (d->history.isEmpty()) {
		d->historyIndex = -1;
	}
	else if (d->historyIndex < 0) {
		d->historyIndex = 0;
	}
	else if (d->historyIndex >= d->history.size()) {
		d->historyIndex = d->history.size() - 1;
	}
}

void DualExplorerPanel::syncFromTree() {
	const auto levelId = d->tree->currentLevelId();
	if (!levelId.isValid()) {
		return;
	}

	const auto address = DirectoryAddress::parse(levelId.toString());
	if (!address) {
		return;
	}

	const bool changed = *address != d->address;
	const auto previous = d->address;
	d->address = *address;
	if (changed) {
		if (!previous.isValid()) {
			d->history = { *address };
			d->historyIndex = 0;
			trimHistory();
			emit historyChanged();
		}
		else if (!d->navigatingHistory) {
			recordAddressInHistory(*address);
			emit historyChanged();
		}
	}
	if (previous != *address) {
		d->breadCrumbs->setAddress(*address);
	}
	applyActiveSelection();
	updateStatus();
	if (changed) {
		emit addressChanged(*address);
	}
}

DirectoryAddress DualExplorerPanel::currentAddress() const {
	return d->address;
}

void DualExplorerPanel::setActive(bool active) {
	const bool changed = d->active != active;
	d->active = active;
	if (changed) {
		setProperty("active", active);
		style()->unpolish(this);
		style()->polish(this);
	}

	// Активной может быть только одна панель: в неактивной снимаем
	// выделение, в активной оставляем ровно один текущий элемент.
	applyActiveSelection();
	updateStatus();
}

bool DualExplorerPanel::isActive() const {
	return d->active;
}

void DualExplorerPanel::applyActiveSelection() {
	auto* selection = d->tree->selectionModel();
	if (!selection) {
		return;
	}

	if (!d->active) {
		selection->clear();
		return;
	}

	auto current = d->tree->currentIndex();
	if (!current.isValid() && d->tree->model() && d->tree->model()->rowCount() > 0) {
		current = d->tree->model()->index(0, 0);
	}

	if (current.isValid()) {
		selection->setCurrentIndex(current,
			QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
		d->tree->scrollTo(current);
	}
}

void DualExplorerPanel::focusTree() {
	d->tree->setFocus(Qt::OtherFocusReason);
}

void DualExplorerPanel::startAddressEditing() {
	d->breadCrumbs->startEditing();
}

void DualExplorerPanel::setShowHidden(bool showHidden) {
	d->provider->setShowHidden(showHidden);
	d->breadCrumbs->setShowHidden(showHidden);
	refresh();
}

bool DualExplorerPanel::showHidden() const {
	return d->provider->showHidden();
}

void DualExplorerPanel::setColumns(const QList<DrillDownColumn>& columns) {
	d->tree->setColumns(columns);
}

void DualExplorerPanel::setAlias(const QString& alias) {
	d->alias = alias;
}

QString DualExplorerPanel::alias() const {
	return d->alias;
}

DrillDownTree* DualExplorerPanel::tree() const {
	return d->tree;
}

BreadCrumbsTree* DualExplorerPanel::breadCrumbs() const {
	return d->breadCrumbs;
}

void DualExplorerPanel::updateStatus() {
	if (!d->status || !d->tree) {
		return;
	}

	const int total = d->tree->model() ? d->tree->model()->rowCount() : 0;
	const int selected = d->tree->selectedNodes().size();

	QString text = tr("Элементов: %1").arg(total);
	if (selected > 0) {
		text += tr(", выбрано: %1").arg(selected);
	}

	if (d->provider && d->provider->showHidden()) {
		text += tr(" · скрытые показаны");
	}

	d->status->setText(text);
}
