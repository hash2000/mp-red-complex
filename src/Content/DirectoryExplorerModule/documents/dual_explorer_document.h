#pragma once
#include "Content/DirectoryExplorerModule/models/directory_address.h"
#include "Content/DirectoryExplorerModule/models/directory_entry.h"
#include "Content/DirectoryExplorerModule/models/directory_search.h"
#include "Content/DirectoryExplorerModule/models/directory_search_address.h"
#include "Libs/BaseWidgets/tree_view/drill_down/drill_down_tree_model.h"
#include "Libs/BaseWidgets/tree_view/i_tree_node.h"
#include "Content/DirectoryExplorerModule/services/directory_operation.h"
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <memory>
#include <optional>

class BackgroundTaskRegistry;
class DirectoryExplorerService;
class DirectorySearchOperation;
class RibbonButton;
class DualExplorerPanel;
class QEvent;
class QKeyEvent;
class QPoint;

/// Документ «Проводник»: две панели, разделённые сплиттером.
///
/// Каждая панель — DualExplorerPanel с адресной строкой BreadCrumbsTree и
/// пошаговым списком DrillDownTree. Документ выполняет команды Total
/// Commander: F5 — копировать в другую панель, Shift+F5 — в буфер обмена,
/// Ctrl+X — вырезать,
/// F6 — переместить, F7 — создать папку, F8 — удалить, F2 — переименовать,
/// F3/F4 — просмотр и правка, Tab — переключение панелей. Все команды
/// продублированы кнопками ленты; группы ленты идут в порядке «Навигация»,
/// «Действия», «Поиск», «Панели» (последняя — только у двухпанельного).
///
/// Состояние хранится в переменных контекста документа: `leftAddress`,
/// `location.left`, `location.right`, `panel.active` и `location` (адрес
/// активной панели для подсказки вкладки). Заголовок вкладки — имя каталога
/// активной панели, если контекст не задал `title` явно.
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

	/// Скопировать адрес активной панели в неактивную: открыть там тот же
	/// каталог. На диск ничего не копируется. false — второй панели нет или
	/// адрес активной панели невалиден.
	bool copyAddressToOtherPanel();

	/// Поменять адреса панелей местами (левая открывает адрес правой и
	/// наоборот). false — панелей меньше двух или адрес невалиден.
	bool swapPanelAddresses();

	/// Вырезать выбранные локальные файлы в буфер обмена (Ctrl+X): QUrl,
	/// текст и собственный mime-тип `application/x-mp-cut-files` со списком
	/// путей UTF-8. Вставка из такого буфера выполняется перемещением.
	bool cutToSystemClipboard();

	/// Скопировать выбранные элементы в неактивную панель. `confirmed` —
	/// пользователь уже подтвердил операцию; иначе показывается диалог.
	void copySelection(bool confirmed = false);

	/// Переместить выбранные элементы в неактивную панель. `confirmed` —
	/// пользователь уже подтвердил операцию; иначе показывается диалог.
	void moveSelection(bool confirmed = false);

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

	void removeSelection();
	void renameCurrent();
	void makeDirectory();
	void editCurrent();

	/// Режим строки поиска: поиск заполняет панель найденным, подсветка
	/// только помечает элементы текущего уровня.
	enum class SearchMode {
		None,
		Search,
		Highlight,
	};

	/// Показать строку поиска и применить параметры поиска.
	void showSearch();
	/// Показать строку подсветки и применить параметры подсветки.
	void showHighlightSearch();
	/// Открыть (visible) или закрыть строку в указанном режиме.
	void setSearchMode(SearchMode mode, bool visible);
	void syncSearchButtons();
	void startSearch(SearchMode mode, const DirectorySearchAddress& search);
	void finishSearch(const DirectoryEntryList& entries, bool cancelled,
		const QString& error);
	void closeSearch();
	void applySearch();
	/// Записать параметры режима (без строки запроса — она в строке поиска).
	void setSearchParameters(const DirectorySearchQuery& query, SearchMode mode);
	/// Параметры режима; неизвестный режим — параметры поиска.
	DirectorySearchQuery& queryForMode(SearchMode mode);
	const DirectorySearchQuery& queryForMode(SearchMode mode) const;
	/// Параметры изменились в панели свойств: применить, если режим открыт.
	void onQueryParametersChanged(SearchMode mode);
	void openSearchSettings();
	void applySearchAddress(const DirectorySearchAddress& search);
	void updateSearchContext();

	/// Запустить операцию над элементами через BackgroundTaskRegistry.
	void startOperation(DirectoryOperation::Kind kind,
		const QList<DirectoryAddress>& sources, const DirectoryAddress& target,
		bool permanentDelete = false);
	BackgroundTaskRegistry* backgroundTasks() const;
	bool deleteModeIsPermanent() const;

	void openNode(const TreeNodePtr& node);
	void launchFile(const DirectoryAddress& address);
	void openArchive(const DirectoryAddress& address);
	void openFileInEditor(const TreeNodePtr& node);
	void openContentInEditor(const TreeNodePtr& node);
	void showNodeContextMenu(const TreeNodePtr& node, const QPoint& globalPos);
	void showEmptyAreaContextMenu(const QPoint& globalPos);
	void showNodeProperties(const TreeNodePtr& node);
	void copyPathToClipboard();
	void copyNameToClipboard();
	void copyToSystemClipboard();
	void pasteFromSystemClipboard();
	/// Положить локальные пути в буфер обмена: QUrl, текст и (для вырезания)
	/// собственный mime-тип. false — записать буфер не удалось.
	bool putPathsToSystemClipboard(const QStringList& paths, bool cut);
	QList<TreeNodePtr> localOperationNodes() const;

	QList<TreeNodePtr> operationNodes(int index) const;
	std::optional<DirectoryAddress> nodeAddress(const TreeNodePtr& node) const;

	/// Заголовок вкладки по каталогу активной панели. Явно заданный в
	/// контексте непустой `title` (например, командой) не перекрывается.
	void updateTitleFromActivePanel();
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
