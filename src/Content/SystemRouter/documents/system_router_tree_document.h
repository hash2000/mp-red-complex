#pragma once
#include "Libs/BaseWidgets/tree_view/i_tree_node.h"
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <functional>
#include <memory>

class LazyTreeWidget;
class SystemRouterService;
/// Документ «Системный маршрутизатор».
///
/// Основной виджет — LazyTreeWidget: дерево узлов с поиском и управляющими
/// кнопками. Документ владеет виджетом, хранит выбранный узел в переменной
/// контекста `selectedNodeId`, запускает команды узла из контекстного меню и
/// отдаёт операции панели свойств.
class SystemRouterTreeDocument final : public DocumentWidget {
	Q_OBJECT
public:
	explicit SystemRouterTreeDocument(SystemRouterService* service,
		QWidget* parent = nullptr);
	~SystemRouterTreeDocument() override;

	LazyTreeWidget* tree() const;

	/// Открыть документ просмотра узла (только чтение).
	void openNodeView(const TreeNodePtr& node);

	/// Открыть тот же документ в режиме редактирования параметров.
	void openNodeProperties(const TreeNodePtr& node);

	/// Открыть документ узла: просмотр или редактирование (режим переключается
	/// и у уже открытой вкладки).
	void openNodeView(const TreeNodePtr& node, bool editMode);

	/// Открыть документ управления базами маршрутизации (синглтон).
	void openDatabasesManager();

	void refresh() override;
	bool save() override;
	QWidget* createPropertiesEditor(QWidget* parent) override;

signals:
	void nodeActivated(const TreeNodePtr& node);
	void errorOccurred(const QString& message);

protected:
	void onContextAttached() override;
	void onContextVariableChanged(const QString& name, const QVariant& value) override;

private:
	void onNodeActivated(const TreeNodePtr& node);
	/// Показать диалог выбора и запуска команд узла.
	void launchNodeScripts(const TreeNodePtr& node);

	/// Создать документ узла заданного типа; ошибки печатаются в консоль.
	void openNodeDocument(const TreeNodePtr& node, const QString& documentId,
		const QString& title, const QString& glyph, const QString& type,
		bool editMode, const std::function<QWidget*()>& factory);

	struct Private;
	std::unique_ptr<Private> d;
};
