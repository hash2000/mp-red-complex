#include "Content/DirectoryExplorerModule/widgets/dual_explorer_panel.h"
#include "Content/DirectoryExplorerModule/data_providers/directory_tree_data_provider.h"
#include "Content/DirectoryExplorerModule/services/directory_explorer_service.h"
#include "Content/DirectoryExplorerModule/services/directory_search_service.h"
#include "Content/DirectoryExplorerModule/widgets/bread_crumbs_tree.h"
#include "Libs/BaseWidgets/tree_view/drill_down/drill_down_tree.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QSet>
#include <optional>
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

	QWidget* addressRow = nullptr;
	std::unique_ptr<DirectoryTreeDataProvider> provider;
	BreadCrumbsTree* breadCrumbs = nullptr;
	DrillDownTree* tree = nullptr;
	QLabel* status = nullptr;
	DirectoryAddress address;
	QString alias;
	bool active = false;

	/// Последний выбранный элемент панели: по нему восстанавливается
	/// курсор при возврате в панель по Tab.
	QVariant selectedId;
	QVariant selectedLevelId;
	int highlighted = 0;
	/// Активный поиск (пока панель показывает результаты).
	std::optional<DirectorySearchAddress> activeSearch;
	/// Поиск, снятый кнопкой «Назад»: «Вперёд» возвращает его параметры.
	std::optional<DirectorySearchAddress> pendingSearch;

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
	d->addressRow = addressRow;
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
	// Адрес `search://...` применяется как поиск: параметры берутся из строки,
	// поэтому состояние кнопок поиска восстанавливается тем же разбором.
	connect(d->breadCrumbs, &BreadCrumbsTree::addressTyped, this,
		[this](const QString& scheme, const QString& text) {
			if (!d->service) {
				return;
			}

			if (scheme == QLatin1String("search")) {
				// Полный адрес поиска: `каталог|запрос|параметры`.
				if (text.contains(QLatin1Char('|'))) {
					const auto parsed = DirectorySearchAddress::parse(
						QStringLiteral("search://") + text, d->address);
					if (!parsed) {
						emit errorOccurred(tr("Некорректный адрес поиска: %1").arg(text));
						return;
					}
					emit searchAddressParsed(*parsed);
					return;
				}

				// Только путь: искать от него с текущими параметрами строки.
				const auto root = d->service->resolve(text, d->address);
				if (!root) {
					emit errorOccurred(tr("Некорректный адрес поиска: %1").arg(text));
					return;
				}
				emit searchAddressRequested(*root);
				return;
			}

			const auto address = d->service->resolve(
				QStringLiteral("%1://%2").arg(scheme, text), d->address);
			if (!address) {
				emit errorOccurred(tr("Некорректный адрес: %1").arg(text));
				return;
			}
			navigateTo(*address);
		});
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
	// «Назад» отменяет поиск: результаты — выход в каталог, подсветку —
	// снятие отметок. Параметры поиска запоминаются для «Вперёд».
	if (isShowingSearchResults() || d->highlighted > 0 || d->activeSearch) {
		return clearSearch(true);
	}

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
	// «Вперёд» после отмены поиска возвращает его параметры и результаты.
	if (restorePendingSearch()) {
		return true;
	}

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
	// «Назад» есть и тогда, когда активен поиск: он снимает результаты или
	// подсветку, даже если истории переходов ещё нет.
	if (isShowingSearchResults() || d->highlighted > 0) {
		return true;
	}

	return d->historyIndex > 0 && d->historyIndex < d->history.size();
}

bool DualExplorerPanel::canGoForward() const {
	if (d->pendingSearch) {
		return true;
	}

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
	if (changed && !isShowingSearchResults()) {
		clearHighlight();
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
		// Тема подсвечивает адресную строку активной панели: по ней видно,
		// какая панель сейчас принимает команды.
		if (d->addressRow) {
			d->addressRow->setProperty("active", active);
			d->addressRow->style()->unpolish(d->addressRow);
			d->addressRow->style()->polish(d->addressRow);
		}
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
		// Выбор запоминается: при возврате в панель курсор встанет на него.
		if (const auto node = d->tree->currentNode()) {
			d->selectedId = node->id();
			d->selectedLevelId = d->tree->currentLevelId();
		}
		selection->clear();
		return;
	}

	// Возврат в панель на том же уровне — курсор на прежнем элементе.
	if (d->selectedId.isValid() && d->selectedLevelId == d->tree->currentLevelId()
		&& d->tree->selectNode(d->selectedId)) {
		if (const auto restored = d->tree->currentIndex(); restored.isValid()) {
			d->tree->scrollTo(restored);
			return;
		}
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

bool DualExplorerPanel::showSearchResults(const DirectorySearchAddress& search,
	const DirectoryEntryList& entries) {
	if (!d->service) {
		return false;
	}

	// Адрес результатов — `search://каталог|запрос|параметры`: по нему
	// панель возвращается в то же состояние, и его можно ввести вручную.
	d->activeSearch = search;
	d->address = search.root;
	d->pendingSearch.reset();
	d->provider->setSearchResults(search.toString(), search.title(), entries,
		search.root.toString());
	clearHighlight();
	if (!d->tree->navigateTo(d->provider->searchLevelId())) {
		return false;
	}

	applySearchSource(search);
	applyActiveSelection();
	updateStatus();
	// Параметры поиска уходят в строку поиска: так же приходит и
	// восстановление поиска кнопкой «Вперёд».
	emit searchApplied(search);
	return true;
}

void DualExplorerPanel::showSearchHighlight(const DirectorySearchAddress& search,
	const DirectoryEntryList& entries) {
	if (isShowingSearchResults()) {
		leaveSearchResults();
	}

	d->activeSearch = search;
	d->pendingSearch.reset();
	if (d->address != search.root) {
		navigateTo(search.root);
	}
	applySearchSource(search);
	highlightEntries(entries);
}

int DualExplorerPanel::highlightEntries(const DirectoryEntryList& entries) {
	QSet<QString> ids;
	for (const auto& entry : entries) {
		ids.insert(entry.address.toString());
	}

	d->highlighted = ids.size();
	d->tree->setHighlightedIds(ids);
	updateStatus();
	return d->highlighted;
}

void DualExplorerPanel::applySearchSource(const DirectorySearchAddress& search) {
	// Крошки показывают путь каталога, а поле ввода — адрес поиска целиком:
	// источник `search`, остаток адреса — `каталог|запрос|параметры`.
	d->breadCrumbs->setAddress(search.root);
	d->breadCrumbs->setSourceAddress(search.display());
}

bool DualExplorerPanel::leaveSearchResults(bool remember) {
	if (!isShowingSearchResults()) {
		return false;
	}

	if (remember) {
		d->pendingSearch = d->activeSearch;
	}

	d->activeSearch.reset();
	d->breadCrumbs->clearSourceAddress();
	d->provider->clearSearchResults();
	if (!d->tree->navigateTo(d->address.toString())) {
		return false;
	}

	syncFromTree();
	applyActiveSelection();
	updateStatus();
	emit searchCleared();
	return true;
}

bool DualExplorerPanel::clearSearch(bool remember) {
	if (isShowingSearchResults()) {
		return leaveSearchResults(remember);
	}

	if (d->highlighted == 0 && !d->activeSearch.has_value()) {
		return false;
	}

	if (remember) {
		d->pendingSearch = d->activeSearch;
	}

	d->activeSearch.reset();
	d->breadCrumbs->clearSourceAddress();
	clearHighlight();
	updateStatus();
	emit searchCleared();
	return true;
}

bool DualExplorerPanel::restorePendingSearch() {
	if (!d->pendingSearch) {
		return false;
	}

	const auto search = *d->pendingSearch;
	d->pendingSearch.reset();
	// Поиск выполняется фоном: панель только просит документ повторить его.
	emit searchRestoreRequested(search);
	return true;
}

bool DualExplorerPanel::hasPendingSearch() const {
	return d->pendingSearch.has_value();
}

QString DualExplorerPanel::addressText() const {
	if (d->activeSearch) {
		return d->activeSearch->toString();
	}

	return d->address.toString();
}

QString DualExplorerPanel::searchTitle() const {
	return d->activeSearch ? d->activeSearch->title() : QString();
}
bool DualExplorerPanel::isShowingSearchResults() const {
	return d->provider && d->tree && d->activeSearch.has_value()
		&& d->provider->isSearchLevel(d->tree->currentLevelId());
}

int DualExplorerPanel::highlightMatches(const DirectorySearchQuery& query,
	QString& error) {
	error.clear();
	if (!d->service) {
		error = tr("Сервис проводника недоступен");
		return 0;
	}

	if (!query.isValid()) {
		clearHighlight();
		return 0;
	}

	// Подсветка работает только по видимому уровню, без рекурсии.
	DirectorySearchQuery levelQuery = query;
	levelQuery.recursive = false;

	DirectorySearchService search(d->service);
	const auto entries = search.search(d->address, levelQuery, {}, error);
	if (!error.isEmpty()) {
		return 0;
	}

	QSet<QString> ids;
	for (const auto& entry : entries) {
		ids.insert(entry.address.toString());
	}

	d->highlighted = ids.size();
	d->tree->setHighlightedIds(ids);
	updateStatus();
	return d->highlighted;
}

void DualExplorerPanel::clearHighlight() {
	d->highlighted = 0;
	d->tree->setHighlightedIds({});
}

int DualExplorerPanel::highlightedCount() const {
	return d->highlighted;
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
	if (d->highlighted > 0 && !isShowingSearchResults()) {
		text += tr(" · найдено: %1").arg(d->highlighted);
	}
	if (isShowingSearchResults()) {
		text += tr(" · результаты поиска");
	}

	d->status->setText(text);
}
