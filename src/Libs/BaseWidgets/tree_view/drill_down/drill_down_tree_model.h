#pragma once
#include "Libs/BaseWidgets/tree_view/i_tree_node.h"

#include <QColor>
#include <QHash>
#include <QIcon>
#include <QList>
#include <QSet>
#include <QStandardItemModel>
#include <QString>
#include <QVector>
#include <functional>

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
///
/// Список уровня строится одним modelReset: элементы собираются вне модели
/// (пока QStandardItem не прикреплён, он ничего не уведомляет), затем
/// вставляются с заблокированными сигналами. Поэтому число уведомлений
/// представлению не зависит от количества строк. Оформление строки (глиф,
/// подсветка) ставится при сборке тем же проходом.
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

	/// Поставщик глифа строки: иконка первой колонки.
	void setRowIconProvider(std::function<QIcon(const TreeNodePtr&)> provider);

	/// Запомнить ids и цвет подсветки без обновления строк: состояние
	/// применяется при следующей перестройке списка.
	void setHighlightState(const QSet<QString>& ids, const QColor& color);

	/// ids подсвеченных строк и цвет подсветки. Значения запоминаются и
	/// применяются заново при каждой перестройке списка.
	void setHighlightedIds(const QSet<QString>& ids, const QColor& color);

	/// Переставить глифы и подсветку у уже построенных строк: один
	/// dataChanged на всю модель вместо уведомления на каждую ячейку.
	void refreshDecorations();

private:
	static QString displayText(const TreeNodePtr& node, const QVariantMap& properties,
		const DrillDownColumn& column);
	QIcon rowIcon(const TreeNodePtr& node) const;
	void decorate(QStandardItem* item, bool highlighted) const;

	QList<DrillDownColumn> _columns;
	QVector<TreeNodePtr> _rowNodes;
	QHash<QString, int> _rowById;
	std::function<QIcon(const TreeNodePtr&)> _iconProvider;
	QSet<QString> _highlightedIds;
	QColor _highlightColor;
};
