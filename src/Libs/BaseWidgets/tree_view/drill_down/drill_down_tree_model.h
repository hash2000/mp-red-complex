#pragma once
#include "Libs/BaseWidgets/tree_view/i_tree_node.h"

#include <QList>
#include <QStandardItemModel>
#include <QString>

/// Колонка списка уровня: заголовок и свойство узла для отображения.
struct DrillDownColumn {
	QString title;
	/// Имя свойства узла; пустая строка — имя самого узла.
	QString property;
	Qt::Alignment alignment = Qt::AlignLeft | Qt::AlignVCenter;
	/// Латинский идентификатор колонки для скриптов и конфигурации.
	QString alias;
	/// Показывать ли колонку (у «Имени» всегда true).
	bool visible = true;
	/// Обязательную колонку нельзя скрыть.
	bool mandatory = false;
};

/// Модель плоского списка уровня.
///
/// Узел прикрепляется к элементу первой колонки через TreeNodeRole —
/// так представление и обработчики работают с теми же узлами, что и
/// ленивое дерево.
class DrillDownTreeModel : public QStandardItemModel {
public:
	explicit DrillDownTreeModel(QObject* parent = nullptr);
	~DrillDownTreeModel() override;

	void setColumns(const QList<DrillDownColumn>& columns);
	const QList<DrillDownColumn>& columns() const;

	/// Перестроить список уровня.
	void setNodes(const TreeNodeList& nodes);

	TreeNodePtr nodeAt(int row) const;
	int rowForNodeId(const QVariant& id) const;

private:
	static QString displayText(const TreeNodePtr& node, const DrillDownColumn& column);

	QList<DrillDownColumn> _columns;
};
