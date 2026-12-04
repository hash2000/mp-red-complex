#pragma once
#include "Content/DirectoryExplorerModule/models/directory_address.h"
#include "Content/DirectoryExplorerModule/models/directory_entry.h"
#include "Content/DirectoryExplorerModule/models/directory_search.h"
#include "Content/DirectoryExplorerModule/models/directory_search_address.h"
#include "Libs/BaseWidgets/tree_view/drill_down/drill_down_tree_model.h"
#include "Libs/BaseWidgets/tree_view/i_tree_node.h"

#include <QWidget>

#include <memory>

class BreadCrumbsTree;
class DirectoryExplorerService;
class DirectoryTreeDataProvider;
class DrillDownTree;
class QLabel;
class QPoint;

/// Панель проводника: адресная строка, список текущего уровня и статус.
///
/// Панель не знает о второй панели и о документе: навигацией управляет
/// DualExplorerDocument, а операции над файлами выполняются через
/// DirectoryExplorerService. Активная панель выделяется свойством `active`
/// (оформление — в теме).
///
/// Поиск: `showSearchResults()` показывает найденное отдельным уровнем
/// (список меняется), `highlightMatches()` только подсвечивает совпадения на
/// текущем уровне, не меняя состав списка.
class DualExplorerPanel : public QWidget {
	Q_OBJECT
public:
	explicit DualExplorerPanel(DirectoryExplorerService* service,
		QWidget* parent = nullptr);
	~DualExplorerPanel() override;

	bool navigateTo(const DirectoryAddress& address);
	bool navigateTo(const QString& text);
	bool refresh();
	bool goUp();
	bool goHome();
	bool goBack();
	bool goForward();
	bool canGoBack() const;
	bool canGoForward() const;
	void setHistoryDepth(int depth);
	int historyDepth() const;

	DirectoryAddress currentAddress() const;
	void setActive(bool active);
	bool isActive() const;

	/// Показать результаты поиска отдельным уровнем панели.
	bool showSearchResults(const DirectorySearchAddress& search,
		const DirectoryEntryList& entries);
	/// Показать подсветку найденного по адресу поиска (список не меняется).
	void showSearchHighlight(const DirectorySearchAddress& search,
		const DirectoryEntryList& entries);
	/// Подсветить уже найденные элементы, вернуть их число.
	int highlightEntries(const DirectoryEntryList& entries);
	/// Снять поиск (результаты или подсветку); remember — вернуть «Вперёд».
	bool clearSearch(bool remember = false);
	/// Вернуть панель из результатов в каталог, где искали.
	bool leaveSearchResults(bool remember = false);
	bool isShowingSearchResults() const;
	/// Применить поиск, снятый кнопкой «Назад» (для «Вперёд»).
	bool restorePendingSearch();
	bool hasPendingSearch() const;
	/// Адрес панели: каталог или `search://...` для результатов.
	QString addressText() const;
	QString searchTitle() const;
private:
	/// Показать адрес поиска в крошках: путь каталога + источник `search`.
	void applySearchSource(const DirectorySearchAddress& search);
public:
	/// Подсветить совпадения на текущем уровне. Возвращает число совпадений.
	int highlightMatches(const DirectorySearchQuery& query, QString& error);
	void clearHighlight();
	int highlightedCount() const;

	void focusTree();
	void startAddressEditing();
	void setShowHidden(bool showHidden);
	bool showHidden() const;
	void setColumns(const QList<DrillDownColumn>& columns);
	void setAlias(const QString& alias);
	QString alias() const;

	DrillDownTree* tree() const;
	BreadCrumbsTree* breadCrumbs() const;

	signals:
	void addressChanged(const DirectoryAddress& address);
	void activeRequested();
	void errorOccurred(const QString& message);
	void nodeActivated(const TreeNodePtr& node);
	void nodeContextMenuRequested(const TreeNodePtr& node, const QPoint& globalPos);
	void emptyAreaContextMenuRequested(const QPoint& globalPos);
	void selectionChanged();
	/// В панели применён поиск, введённый адресом `search://...`.
	void searchApplied(const DirectorySearchAddress& search);
	/// В адресной строке выбрана подсистема `search`: применить поиск от
	/// указанного каталога с текущими параметрами строки поиска.
	void searchAddressRequested(const DirectoryAddress& root);
	/// В адресной строке введён полный адрес поиска `search://...`: применить
	/// его параметры целиком.
	void searchAddressParsed(const DirectorySearchAddress& search);
	/// Поиск снят: панель снова показывает каталог.
	void searchCleared();
	/// «Вперёд»: повторить поиск по сохранённому адресу (запускает документ).
	void searchRestoreRequested(const DirectorySearchAddress& search);
	void historyChanged();
	void panelSwitchRequested(bool forward);

protected:
	bool eventFilter(QObject* watched, QEvent* event) override;

private:
	void syncFromTree();
	void recordAddressInHistory(const DirectoryAddress& address);
	void trimHistory();
	void updateStatus();
	void installActivationFilter();
	void applyActiveSelection();

	class Private;
	std::unique_ptr<Private> d;
};
