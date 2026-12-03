#pragma once
#include "Content/DirectoryExplorerModule/models/directory_address.h"
#include "Libs/BaseWidgets/tree_view/drill_down/drill_down_tree_model.h"
#include "Libs/BaseWidgets/tree_view/i_tree_node.h"
#include "Libs/Engine/ui/doc_widget.h"

#include <memory>
#include <optional>

class DirectoryExplorerService;
class DualExplorerPanel;
class QEvent;
class QKeyEvent;
class QPoint;

/// Документ «Проводник»: две панели, разделённые сплиттером.
///
/// Каждая панель — DualExplorerPanel с адресной строкой BreadCrumbsTree и
/// пошаговым списком DrillDownTree. Документ выполняет команды Total
/// Commander: F5 — копировать, F6 — переместить, F7 — создать папку,
/// F8 — удалить, F2 — переименовать, F3/F4 — просмотр и правка, Tab —
/// переключение панелей. Все команды продублированы кнопками ленты.
///
/// Состояние хранится в переменных контекста документа: `leftAddress`,
/// `location.left`, `location.right`, `panel.active` и `location` (активная
/// (адрес активной панели для подсказки вкладки).
class DualExplorerDocument : public DocumentWidget {
	Q_OBJECT
public:
	explicit DualExplorerDocument(DirectoryExplorerService* service,
		QWidget* parent = nullptr);
	~DualExplorerDocument() override;

	DualExplorerPanel* leftPanel() const;
	DualExplorerPanel* rightPanel() const;
	DualExplorerPanel* panel(int index) const;
	DualExplorerPanel* activePanel() const;
	int activePanelIndex() const;
	int panelCount() const;

	/// Сделать панель активной; `focus` — передать ей клавиатурный фокус.
	void setActivePanel(int index, bool focus = true);

	/// Перейти в панели по адресу (относительный разрешается от её адреса).
	bool navigate(int index, const QString& address);

	void refresh() override;
	bool save() override;
	QWidget* createPropertiesEditor(QWidget* parent) override;
	QList<DocumentPropertyGroup> createPropertyGroups(QWidget* parent) override;

signals:
	/// Активная панель изменилась: 0 — левая, 1 — правая.
	void activePanelChanged(int index);

protected:
	/// Общая реализация для двухпанельного и однопанельного документов.
	DualExplorerDocument(DirectoryExplorerService* service, int panelCount,
		QWidget* parent);

	void onContextAttached() override;
	void applyDocumentVariable(const QString& name, const QVariant& value) override;
	void keyPressEvent(QKeyEvent* event) override;
	bool eventFilter(QObject* watched, QEvent* event) override;

private:
	void createRibbon();
	void createShortcuts();

	void switchPanel();
	void goUp();
	void goHome();
	void focusAddress();
	void toggleHidden();

	void copySelection();
	void moveSelection();
	void removeSelection();
	void renameCurrent();
	void makeDirectory();
	void editCurrent();

	void openNode(const TreeNodePtr& node);
	void openFileInEditor(const TreeNodePtr& node);
	void openContentInEditor(const TreeNodePtr& node);
	void showNodeContextMenu(const TreeNodePtr& node, const QPoint& globalPos);
	void showEmptyAreaContextMenu(const QPoint& globalPos);
	void showNodeProperties(const TreeNodePtr& node);
	void copyPathToClipboard();
	void copyNameToClipboard();
	void copyToSystemClipboard();
	void pasteFromSystemClipboard();
	QList<TreeNodePtr> localOperationNodes() const;

	QList<TreeNodePtr> operationNodes(int index) const;
	std::optional<DirectoryAddress> nodeAddress(const TreeNodePtr& node) const;

	void updateContextVariables();
	void updateHistoryButtons();
	void setHistoryDepth(int depth);
	void applyColumns(const QList<DrillDownColumn>& columns, bool updateEditor);
	QList<DrillDownColumn> visibleColumns() const;
	QString columnsJson() const;
	void logError(const QString& message);
	void logSuccess(const QString& message);
	void logInfo(const QString& message);

	struct Private;
	std::unique_ptr<Private> d;
};
