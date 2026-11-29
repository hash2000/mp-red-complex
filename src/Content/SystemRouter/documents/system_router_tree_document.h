#pragma once
#include "Libs/BaseWidgets/tree_view/i_tree_node.h"
#include "Libs/Engine/ui/doc_widget.h"

#include <functional>
#include <memory>

class LazyTreeWidget;
class SystemRouterService;
struct SystemRouterScriptPreview;

/// Документ «Системный маршрутизатор».
///
/// Основной виджет — LazyTreeWidget: дерево узлов с поиском и управляющими
/// кнопками. Документ владеет виджетом, хранит выбранный узел в переменной
/// контекста `selectedNodeId`, выполняет скрипты по двойному щелчку и отдаёт
/// операции панели свойств.
class SystemRouterTreeDocument final : public DocumentWidget {
	Q_OBJECT
public:
	explicit SystemRouterTreeDocument(SystemRouterService* service,
		QWidget* parent = nullptr);
	~SystemRouterTreeDocument() override;

	LazyTreeWidget* tree() const;

	/// Открыть документ параметров узла (редактирование) из контекстного меню.
	void openNodeProperties(const TreeNodePtr& node);

	/// Открыть документ просмотра узла (только чтение).
	void openNodeView(const TreeNodePtr& node);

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
	void toggleNodeExpansion(const TreeNodePtr& node);
	void executePreview(const TreeNodePtr& node,
		const SystemRouterScriptPreview& preview);

	/// Есть ли у узла параметры для просмотра: свойства узла без служебного
	/// глифа и без mime-типа `application/x-mp-hidden`.
	bool hasDisplayedParameters(const TreeNodePtr& node) const;

	/// Создать документ узла заданного типа; ошибки печатаются в консоль.
	void openNodeDocument(const TreeNodePtr& node, const QString& documentId,
		const QString& title, const QString& glyph, const QString& type,
		const std::function<QWidget*()>& factory);

	struct Private;
	std::unique_ptr<Private> d;
};
