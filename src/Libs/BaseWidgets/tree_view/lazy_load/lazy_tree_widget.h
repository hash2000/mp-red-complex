#pragma once
#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_node_clipboard.h"

#include <QString>
#include <QVariant>
#include <QWidget>

#include <memory>
#include <vector>

using LazyTreeNodePtr = std::shared_ptr<class ILazyTreeNode>;
using LazyTreeNodeList = std::vector<LazyTreeNodePtr>;

class ILazyNodesDataProvider;
class LazyTreeView;
class QLineEdit;
class QMenu;

/// Обёртка над LazyTreeView: панель инструментов и окно поиска.
///
/// Обычный и поисковый вид дерева используют один поставщик данных:
/// поиск выполняет поставщик, поэтому результат содержит нужных предков
/// и раскрывается по тем же правилам, что и обычное дерево.
/// Копирование узла кладёт в буфер обмена JSON узла (см.
/// LazyTreeNodeClipboard): идентификатор позволяет вставке продублировать
/// запись базы, а параметры из JSON добавляются к данным узла при вставке.
class LazyTreeWidget : public QWidget {
	Q_OBJECT
public:
	explicit LazyTreeWidget(ILazyNodesDataProvider* provider, QWidget* parent = nullptr);
	~LazyTreeWidget() override;

	ILazyNodesDataProvider* provider() const;
	/// Переключить панель на другого поставщика и перечитать дерево.
	void setProvider(ILazyNodesDataProvider* provider);
	LazyTreeView* treeView() const;
	LazyTreeView* searchView() const;
	QLineEdit* searchLineEdit() const;

	bool isSearchMode() const;

	/// Подтверждать удаление через диалог (по умолчанию true).
	void setConfirmDelete(bool confirm);
	bool confirmDelete() const;

	/// Подтверждать перезапись параметров существующего узла при вставке
	/// в узел (по умолчанию true).
	void setConfirmOverwrite(bool confirm);
	bool confirmOverwrite() const;

	/// Сохранить узел у поставщика и обновить его в дереве.
	bool updateNode(const QVariant& nodeId, const LazyTreeNodePtr& nodeData);

	/// Полное обновление дерева.
	void refreshAll();

	/// Сбросить поиск и вернуться к обычному виду.
	void clearSearch();

	// ------------------------------------------------- копирование и вставка
	/// Положить узел в буфер обмена: JSON узла без параметров (`properties`
	/// пуст, он нужен, чтобы добавить параметры, которых нет в базе).
	bool copyNodeToClipboard(const QVariant& nodeId);

	/// Есть ли в буфере обмена JSON узла, пригодный для вставки.
	bool canPasteNode() const;

	/// Вставить узел из буфера обмена ребёнком parentId (пустой — в корень).
	/// withChildren — скопировать всё поддерево, сохранив иерархию.
	/// created — созданный узел (если он уже сохранён в базе).
	bool pasteNodeFromClipboard(const QVariant& parentId, bool withChildren,
		LazyTreeNodePtr* created = nullptr);

	/// Перезаписать данные узла targetId данными из буфера обмена.
	/// Идентификатор и родитель узла не меняются.
	bool pasteIntoNode(const QVariant& targetId);

signals:
	void nodeMoved(const LazyTreeNodePtr& node, const LazyTreeNodePtr& newParent);
	void nodeRenamed(const LazyTreeNodePtr& node, const QString& newName);
	void nodeRemoved(const LazyTreeNodePtr& node);
	void nodeAdded(const LazyTreeNodePtr& node);
	/// Узел скопирован в буфер обмена.
	void nodeCopied(const LazyTreeNodePtr& node);
	/// Узел вставлен из буфера обмена (уже сохранён в базе).
	void nodePasted(const LazyTreeNodePtr& node);
	void emptyAreaClicked();
	void nodeActivated(const LazyTreeNodePtr& node);
	void selectionChanged(const LazyTreeNodePtr& node);
	void errorOccurred(const QString& message);

protected:
	/// Добавить доменные пункты в контекстное меню узла. Вызывается перед
	/// показом меню; node == nullptr для пустой области.
	virtual void extendContextMenu(QMenu& menu, const LazyTreeNodePtr& node);

private slots:
	void onSearchTextChanged(const QString& text);
	void onSearchPerform();
	void onAddNode();
	void onDeleteNode();
	void onEditNode();
	void onBackToNormalView();
	void onRefreshNode();
	void onContextMenu(const QPoint& pos);
	void onCurrentNodeChanged(const LazyTreeNodePtr& node);

private:
	class Private;
	std::unique_ptr<Private> d;
};
