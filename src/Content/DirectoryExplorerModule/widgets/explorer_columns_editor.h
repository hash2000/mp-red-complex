#pragma once
#include "Libs/BaseWidgets/tree_view/drill_down/drill_down_tree_model.h"

#include <QWidget>

#include <memory>

/// Редактор состава, порядка и видимости колонок проводника.
///
/// alias колонки — латинский идентификатор для скриптов; колонка «Имя»
/// обязательна и не может быть скрыта.
class ExplorerColumnsEditor : public QWidget {
	Q_OBJECT
public:
	explicit ExplorerColumnsEditor(const QList<DrillDownColumn>& columns,
		QWidget* parent = nullptr);
	~ExplorerColumnsEditor() override;

	QList<DrillDownColumn> columns() const;
	void setColumns(const QList<DrillDownColumn>& columns);

signals:
	void columnsChanged(const QList<DrillDownColumn>& columns);

private:
	void rebuild();
	void moveSelected(int delta);
	void syncVisibility();

	class Private;
	std::unique_ptr<Private> d;
};
