#pragma once
#include "Libs/BaseWidgets/tree_view/drill_down/drill_down_tree_model.h"

#include <QSet>
#include <QTreeView>

#include <memory>

class IDrillDownTreeDataProvider;
class QContextMenuEvent;
class QEvent;

/// Пошаговое дерево: показывает один уровень дерева плоским списком.
///
/// Проваливание в каталог заменяет список следующего уровня; «вверх»
/// возвращает к родителю. Колонки описывают дополнительные свойства узлов
/// (`sizeText`, `modifiedText`, `type`, `attributes`). Узлы — общие с
/// LazyTreeView (`ITreeNode`, `TreeNodeRole`), поэтому данные можно
/// переиспользовать в обоих представлениях.
///
/// Клавиатура: Enter — войти в каталог или активировать файл, Backspace —
/// на уровень выше, Tab — переключить панель (сигнал panelSwitchRequested).
/// Щелчок по заголовку сортирует уровень; каталоги всегда остаются выше
/// файлов. Правая кнопка мыши открывает контекстное меню узла.
class DrillDownTree : public QTreeView {
	Q_OBJECT
public:
	explicit DrillDownTree(QWidget* parent = nullptr);
	~DrillDownTree() override;

	void setDataProvider(IDrillDownTreeDataProvider* provider);
	IDrillDownTreeDataProvider* dataProvider() const;

	/// Колонки списка; первая колонка — имя (property пустое).
	void setColumns(const QList<DrillDownColumn>& columns);
	QList<DrillDownColumn> columns() const;
	/// Индекс видимой колонки по её латинскому alias; -1 — не найдена.
	int columnIndex(const QString& alias) const;

	/// Сортировать текущий уровень по колонке. Каталоги остаются выше файлов
	/// независимо от направления сортировки.
	void sortByColumn(int column, Qt::SortOrder order);
	int sortColumn() const;
	Qt::SortOrder sortOrder() const;

	/// Показать уровень. При ошибке источник остаётся прежним.
	bool navigateTo(const QVariant& levelId);

	/// Перечитать текущий уровень, сохранив выбранные элементы.
	bool refresh();

	/// Перейти к родителю текущего уровня.
	bool navigateUp();

	QVariant currentLevelId() const;
	TreeNodePtr currentLevel() const;
	TreeNodePtr currentNode() const;
	QList<TreeNodePtr> selectedNodes() const;

	/// Активировать текущий элемент: каталог — провалиться, файл — сигнал.
	void activateCurrent();

	bool selectNode(const QVariant& id);

	/// Подсветить узлы по их id (например, найденные элементы).
	/// Пустой набор снимает подсветку; она сохраняется при сортировке и
	/// обновлении уровня.
	void setHighlightedIds(const QSet<QString>& ids);
	QSet<QString> highlightedIds() const;

	/// Имя свойства узла, по которому дерево отличает каталог от файла.
	static QString directoryPropertyName();

signals:
	void levelChanged(const TreeNodePtr& level);
	void nodeActivated(const TreeNodePtr& node);
	void currentNodeChanged(const TreeNodePtr& node);
	void panelSwitchRequested(bool forward);
	void errorOccurred(const QString& message);
	void emptyAreaClicked();
	/// Запрошено контекстное меню пустой области (позиция в глобальных координатах).
	void emptyAreaContextMenuRequested(const QPoint& globalPos);
	/// Запрошено контекстное меню узла (правая кнопка мыши).
	void nodeContextMenuRequested(const TreeNodePtr& node, const QPoint& globalPos);

protected:
	void keyPressEvent(QKeyEvent* event) override;
	void mousePressEvent(QMouseEvent* event) override;
	void mouseDoubleClickEvent(QMouseEvent* event) override;
	void contextMenuEvent(QContextMenuEvent* event) override;
	void changeEvent(QEvent* event) override;
	bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
	void onDoubleClicked(const QModelIndex& index);
	void onCurrentChanged(const QModelIndex& current, const QModelIndex& previous);
	void onHeaderClicked(int column);

private:
	class Private;
	std::unique_ptr<Private> d;
};
