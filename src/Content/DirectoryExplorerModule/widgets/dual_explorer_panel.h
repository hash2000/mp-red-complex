#pragma once
#include "Content/DirectoryExplorerModule/models/directory_address.h"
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
