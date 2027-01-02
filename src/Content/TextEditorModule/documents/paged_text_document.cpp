#include "Content/TextEditorModule/documents/paged_text_document.h"
#include "Content/TextEditorModule/documents/text_document_options.h"
#include "Content/TextEditorModule/services/text_cache_service.h"
#include "Libs/BaseWidgets/editor/formatters/formatter_plugin_manager.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"
#include "Libs/BaseWidgets/editor/languages/language_info.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/editor/navigation/text_navigation.h"
#include "Libs/BaseWidgets/editor/widgets/editor_encodings.h"
#include "Libs/BaseWidgets/editor/widgets/editor_settings_builder.h"
#include "Libs/BaseWidgets/editor/widgets/encoding_dialog.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"
#include "Libs/BaseWidgets/editor/widgets/replace_dialog.h"
#include "Libs/BaseWidgets/editor/widgets/search_bar.h"
#include "Libs/BaseWidgets/properties/elided_path_field.h"
#include "Libs/BaseWidgets/ribbon/document_ribbon.h"
#include "Libs/BaseWidgets/ribbon/ribbon_button.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_buffer.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/services/services_registry.h"
#include "Content/TextEditorModule/services/block_link_registry.h"
#include "Libs/BaseWidgets/editor/widgets/fold_theme.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/DocumentsUI/themes/reading_layout_theme.h"
#include "Libs/DocumentsUI/ui/main_window.h"
#include "Libs/Resources/resources.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QCompleter>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>

#include <QPushButton>
#include <QSignalBlocker>
#include <QScrollBar>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QUuid>
#include <QVBoxLayout>
#include <QWidget>

#include <optional>

#include <algorithm>

namespace {
/// Имя буфера контекста, к которому подключается документ.
const QString kDataBufferName = QStringLiteral("data");
/// Имя переменной контекста с текстом документа без файла.
const QString kDataVariableName = QStringLiteral("data");

/// Связь редактора блока с основным документом.
const QString kBlockParentVariable = QStringLiteral("block.parent");
const QString kBlockStartVariable = QStringLiteral("block.start");
const QString kBlockEndVariable = QStringLiteral("block.end");
const QString kBlockMarkersVariable = QStringLiteral("block.markers");
const QString kBlockHashVariable = QStringLiteral("block.hash");

QString textHash(const QString& text) {
	return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(),
		QCryptographicHash::Sha256).toHex());
}
} // namespace

struct PagedTextDocument::Private {
	PagedTextDocument* q = nullptr;
	PagedTextEditor* editor = nullptr;
	DocumentRibbon* ribbon = nullptr;
	RibbonButton* searchButton = nullptr;
	RibbonButton* replaceButton = nullptr;
	ReplaceDialog* replaceDialog = nullptr;
	RibbonButton* formatButton = nullptr;
	RibbonButton* highlightButton = nullptr;
	RibbonButton* saveButton = nullptr;
	RibbonButton* openButton = nullptr;
	RibbonButton* undoButton = nullptr;
	RibbonButton* redoButton = nullptr;
	RibbonButton* cutButton = nullptr;
	RibbonButton* copyButton = nullptr;
	RibbonButton* pasteButton = nullptr;
	RibbonButton* requestWriteAccessButton = nullptr;
	RibbonButton* releaseWriteAccessButton = nullptr;
	const LanguageService* languages = nullptr;
	FormatterPluginManager* formatters = nullptr;

	QWidget* searchBar = nullptr;
	SearchBar* search = nullptr;

	// Свойства пересоздаются панелью, поэтому указатели на их виджеты
	// должны обнуляться при удалении старой панели.
	QPointer<QLabel> linesLabel;
	QPointer<QLabel> statusLabel;
	QPointer<QLabel> cursorLabel;
	QPointer<ElidedPathField> pathField;
	QPointer<QLabel> encodingLabel;
	QPointer<QLabel> maxLineLabel;
	QPointer<QLabel> sizeLabel;
	QPointer<QLabel> dirtyPagesLabel;
	QPointer<QLabel> bufferLabel;
	QPointer<QLabel> spilledLabel;
	QPointer<QCheckBox> caseSensitiveCheck;
	QPointer<QCheckBox> lineNumbersCheck;
	QPointer<QCheckBox> cursorLineHighlightCheck;
	QPointer<QCheckBox> readingCheck;
	QPointer<QCheckBox> foldCheck;
	QPointer<QCheckBox> nestedCheck;
	QPointer<QCheckBox> embeddedCheck;
	QPointer<QCheckBox> blockHighlightCheck;

	/// Режим чтения: поля и максимальная ширина колонки из темы
	/// (`assets/themes/{theme}/reading.yaml`), как в просмотре узлов.
	bool readingMode = false;
	QMargins readingMargins = ReadingLayoutTheme::defaultContentMargins();
	int readingMaxWidth = ReadingLayoutTheme::defaultContentMaxWidth();
	/// Перенос строк до включения режима чтения: выключаем его обратно.
	bool wordWrapBeforeReading = false;
	QPointer<QComboBox> fontSizeCombo;
	QPointer<QCheckBox> wordWrapCheck;
	QPointer<QComboBox> highlightingCombo;

	QString path;
	/// Ревизия файла на диске, с которой открыт/сохранён родительский
	/// документ: защищает связанный блок от записи в устаревший буфер.
	QDateTime fileStampModified;
	qint64 fileStampSize = -1;

	/// Кеш в базе: страницы, история отмены и состояние сессии. Сервис
	/// берётся из контекста; nullptr — база недоступна, работает temp.
	/// QPointer: сервис принадлежит реестру и может быть уничтожен раньше
	/// документа при завершении приложения.
	QPointer<TextCacheService> cache;
	QTimer* autosaveTimer = nullptr;
	/// Идёт восстановление из кеша: автосохранение не должно перезаписать
	/// состояние до того, как выставлены курсоры и прокрутка.
	bool restoring = false;
	/// При привязке контекста редактор только применяет стартовые переменные;
	/// сигналы редактора не должны перезаписывать их до завершения настройки.
	bool attachingContext = false;
	/// Пользователь отказался от несохранённых правок: сессию не сохранять.
	bool discarded = false;
	/// Вкладка закрыта пользователем: таймер автосохранения больше не должен
	/// вернуть её сессию в кеш.
	bool closed = false;
	/// Состояние, загруженное из кеша при привязке контекста.
	std::optional<TextCacheSession> cachedSession;

	/// Режим данных: содержимое берётся из переменной контекста `data` и
	/// возвращается в неё при сохранении, файл при этом не обязателен. Так
	/// работают свойства-команды SystemRouter и команда `documents ... data=`.
	bool dataMode = false;
	/// `data` пришла вместе с существующим файлом: источник истины — файл.
	bool dataFromFile = false;

	/// Связь с родительским документом, если это редактор блока.
	QPointer<BlockLinkRegistry> blockLinks;
	QPointer<PagedTextDocument> blockParent;
	QMetaObject::Connection blockLinkConnection;
	QString blockParentSession;
	int blockStartLine = -1;
	int blockEndLine = -1;
	bool blockIncludeMarkers = false;
	QString blockExpectedHash;

	/// Общий буфер из контекста (`data`); nullptr — обычный файл/без имени.
	std::shared_ptr<ContextBuffer> sharedBuffer;
	QString sharedBufferName;
	QMetaObject::Connection bufferConnection;
	QPointer<QLabel> bufferModeLabel;
	QMenu* openMenu = nullptr;
	QMenu* saveMenu = nullptr;

	/// Реестр стратегий Ctrl+Left/Right: хранит экземпляр стратегии, пока
	/// жив документ, — редактор держит только указатель.
	TextNavigationStrategyRegistry navigationStrategies;

	void createRibbon();
	QWidget* createSearchBar();
	void setSearchVisible(bool visible);
	/// Открыть диалог «Поиск и замена», синхронизированный с поиском.
	void showReplaceDialog();
	/// Открыть блок в новом редакторе (с маркерами start/end или без них).
	void openBlockInEditor(int startLine, int endLine, bool includeMarkers);
	/// Подключить редактор блока к основному документу.
	void setupBlockLink();
	/// Сохранить блок в буфер основного документа.
	bool saveLinkedBlock();

	// ------------------------------------------------ кеш и автовосстановление
	/// Идентификатор сессии в кеше — namespace контекста документа.
	QString sessionId() const;
	void setupCache();
	void scheduleAutosave();
	/// Сохранить состояние в кеш; removeWhenClean — удалить сессию, если
	/// сохранять нечего.
	void saveSessionNow(bool saveEvenIfClean = false);
	/// Загрузить состояние из кеша в уже открытый редактор.
	void restoreCacheState(const TextCacheSession& session);
	/// Настройки редактора документа для сессии (JSON).
	QByteArray editorSettings() const;
	/// Применить сохранённые настройки редактора.
	void applyEditorSettings(const QByteArray& settings);
	void syncEncodingLabel();
	void syncFontSize(int size);
	void syncWordWrap(bool enabled);
	void syncHighlightingCombo();
	void updateFormatButton();
	void updateHighlightButton();
	/// Доступность кнопок правки (сохранение, отмена, повтор, выделение).
	void updateEditButtons();
	void updateInfoLabels();
	QWidget* createInfoWidget(QWidget* parent);
	/// Отступы и ширина колонки чтения из темы (при наличии ресурсов).
	void loadReadingTheme();
	/// Применить или снять режим чтения у редактора.
	void applyReadingMode();
	void formatDocument();
	void saveDocument();
	/// Спросить подтверждение, если правки будут потеряны.
	bool confirmDiscard();
	/// Применить глобальные параметры текстовых документов как значения
	/// по умолчанию (шрифт, перенос строк, кодировка, предел буфера).
	void applyTextDefaults();
	/// Цвета блоков и кнопок сворачивания из темы профиля.
	void loadFoldTheme();
	/// Язык, переданный при открытии блока (`language`), если он известен.
	void applyRequestedLanguage();
	/// Применить стартовые параметры форматирования из контекста (их передаёт
	/// внешний документ, например FetchApi при редактировании тела запроса).
	void applyRequestedEditorFormat();
	/// Записать текущие настройки редактора в переменные контекста: по ним
	/// внешний документ забирает их после сохранения.
	void syncEditorContextVariables();
	void showEncodingDialog();

	/// Подключить общий буфер контекста и обновить состояние документа.
	void attachSharedBuffer(const std::shared_ptr<ContextBuffer>& buffer,
		const QString& name);
	void detachSharedBuffer();
	/// Состояние доступа: кнопки запроса/передачи и подписи.
	void updateBufferAccess();

	/// Меню «Открыть»: файл и список буферов контекста.
	void refreshOpenMenu();
	void chooseOpenFile();
	void chooseSaveAs();
	void chooseSaveToBuffer();
	/// Показать текст из переменной контекста `data` как исходное содержимое.
	void applyDataText(const QString& data);
	/// Вернуть текущий текст в переменную контекста `data` (режим данных).
	bool persistData();
	/// Записать текущее содержимое в файл. Для общего буфера запись идёт
	/// через буфер, после чего документ отключается от контекста.
	bool saveToPath(const QString& path);
};

void PagedTextDocument::Private::createRibbon() {
	ribbon = new DocumentRibbon(q);

	auto* fileGroup = ribbon->addGroup(PagedTextDocument::tr("Файл"));
	connect(ribbon->addButton(fileGroup, QStringLiteral("🗋"), PagedTextDocument::tr("Новый файл")),
		&RibbonButton::clicked, q, [this] {
			if (confirmDiscard()) {
				q->newFile();
			}
		});
	openButton = ribbon->addButton(fileGroup, QStringLiteral("📂"),
		PagedTextDocument::tr("Открыть файл или буфер контекста"));
	openButton->setObjectName(QStringLiteral("PagedOpenButton"));
	connect(openButton, &RibbonButton::clicked, q, [this] {
		chooseOpenFile();
	});
	openMenu = new QMenu(openButton);
	openMenu->setObjectName(QStringLiteral("PagedOpenMenu"));
	connect(openMenu, &QMenu::aboutToShow, q, [this] {
		refreshOpenMenu();
	});
	openButton->mainButton()->setMenu(openMenu);
	openButton->mainButton()->setPopupMode(QToolButton::MenuButtonPopup);
	connect(ribbon->addButton(fileGroup, QStringLiteral("⟳"), PagedTextDocument::tr("Перечитать файл")),
		&RibbonButton::clicked, q, [this] {
			if (!path.isEmpty() && confirmDiscard()) {
				q->openFile(path);
			}
		});
	saveButton = ribbon->addButton(fileGroup, QStringLiteral("💾"),
		PagedTextDocument::tr("Сохранить"));
	saveButton->setObjectName(QStringLiteral("PagedSaveButton"));
	connect(saveButton, &RibbonButton::clicked, q, [this] {
		saveDocument();
	});
	saveMenu = new QMenu(saveButton);
	saveMenu->setObjectName(QStringLiteral("PagedSaveMenu"));
	auto* saveAsAction = saveMenu->addAction(PagedTextDocument::tr("Сохранить как…"));
	saveAsAction->setObjectName(QStringLiteral("PagedSaveAsAction"));
	connect(saveAsAction, &QAction::triggered, q, [this] {
		chooseSaveAs();
	});
	auto* saveToBufferAction = saveMenu->addAction(
		PagedTextDocument::tr("Сохранить в другой буфер…"));
	saveToBufferAction->setObjectName(QStringLiteral("PagedSaveToBufferAction"));
	connect(saveToBufferAction, &QAction::triggered, q, [this] {
		chooseSaveToBuffer();
	});
	saveButton->mainButton()->setMenu(saveMenu);
	saveButton->mainButton()->setPopupMode(QToolButton::MenuButtonPopup);

	auto* editGroup = ribbon->addGroup(PagedTextDocument::tr("Правка"));
	undoButton = ribbon->addButton(editGroup, QStringLiteral("↶"),
		PagedTextDocument::tr("Отменить правку"));
	undoButton->setObjectName(QStringLiteral("PagedUndoButton"));
	connect(undoButton, &RibbonButton::clicked, q, [this] {
		editor->undo();
	});
	redoButton = ribbon->addButton(editGroup, QStringLiteral("↷"),
		PagedTextDocument::tr("Повторить отменённую правку"));
	redoButton->setObjectName(QStringLiteral("PagedRedoButton"));
	connect(redoButton, &RibbonButton::clicked, q, [this] {
		editor->redo();
	});
	cutButton = ribbon->addButton(editGroup, QStringLiteral("✂️"),
		PagedTextDocument::tr("Вырезать выделенное в буфер обмена"));
	cutButton->setObjectName(QStringLiteral("PagedCutButton"));
	connect(cutButton, &RibbonButton::clicked, q, [this] {
		editor->cut();
	});
	copyButton = ribbon->addButton(editGroup, QStringLiteral("⧉"),
		PagedTextDocument::tr("Копировать выделенное в буфер обмена"));
	copyButton->setObjectName(QStringLiteral("PagedCopyButton"));
	connect(copyButton, &RibbonButton::clicked, q, [this] {
		editor->copy();
	});
	pasteButton = ribbon->addButton(editGroup, QStringLiteral("📋"),
		PagedTextDocument::tr("Вставить из буфера обмена"));
	pasteButton->setObjectName(QStringLiteral("PagedPasteButton"));
	connect(pasteButton, &RibbonButton::clicked, q, [this] {
		editor->paste();
	});

	requestWriteAccessButton = ribbon->addButton(editGroup, QStringLiteral("🔓"),
		PagedTextDocument::tr("Получить доступ на запись к общему буферу"));
	requestWriteAccessButton->setObjectName(QStringLiteral("PagedRequestWriteAccessButton"));
	connect(requestWriteAccessButton, &RibbonButton::clicked, q, [this] {
		if (!editor->requestBufferWriteAccess() && statusLabel) {
			statusLabel->setText(PagedTextDocument::tr(
				"Общий буфер занят другим писателем"));
		}
		updateBufferAccess();
	});

	releaseWriteAccessButton = ribbon->addButton(editGroup, QStringLiteral("🔒"),
		PagedTextDocument::tr("Вернуть буфер: отдать эксклюзивный доступ"));
	releaseWriteAccessButton->setObjectName(QStringLiteral("PagedReleaseWriteAccessButton"));
	connect(releaseWriteAccessButton, &RibbonButton::clicked, q, [this] {
		editor->releaseBufferWriteAccess();
		updateBufferAccess();
	});

	formatButton = ribbon->addButton(editGroup, QStringLiteral("✨"),
		PagedTextDocument::tr("Форматировать документ (несохранённый — "
			"только в памяти)"));
	formatButton->setObjectName(QStringLiteral("PagedFormatButton"));
	connect(formatButton, &RibbonButton::clicked, q, [this] {
		formatDocument();
	});

	highlightButton = ribbon->addButton(editGroup, QStringLiteral("🎨"),
		PagedTextDocument::tr("Подсветка текста (включить/выключить)"));
	highlightButton->setObjectName(QStringLiteral("PagedHighlightButton"));
	highlightButton->setCheckable(true);
	highlightButton->setChecked(editor->isHighlightingEnabled());
	connect(highlightButton, &RibbonButton::toggled, q, [this](bool checked) {
		editor->setHighlightingEnabled(checked);
	});

	auto* blocksGroup = ribbon->addGroup(PagedTextDocument::tr("Блоки"));
	auto* unfoldAllButton = ribbon->addButton(blocksGroup, QStringLiteral("⊞"),
		PagedTextDocument::tr("Развернуть все блоки"));
	unfoldAllButton->setObjectName(QStringLiteral("PagedUnfoldAllButton"));
	connect(unfoldAllButton, &RibbonButton::clicked, q, [this] {
		editor->unfoldAll();
	});

	auto* searchGroup = ribbon->addGroup(PagedTextDocument::tr("Поиск"));
	searchButton = ribbon->addButton(searchGroup, QStringLiteral("🔍"),
		PagedTextDocument::tr("Поиск (показать/скрыть)"), QStringLiteral("search"));
	searchButton->setCheckable(true);
	connect(searchButton, &RibbonButton::toggled, q, [this](bool checked) {
		setSearchVisible(checked);
	});

	replaceButton = ribbon->addButton(searchGroup, QStringLiteral("⇋"),
		PagedTextDocument::tr("Замена — найти и заменить в диалоге"));
	replaceButton->setObjectName(QStringLiteral("PagedReplaceButton"));
	connect(replaceButton, &RibbonButton::clicked, q, [this] {
		showReplaceDialog();
	});

	connect(ribbon, &DocumentRibbon::propertiesRequested, q,
		[this](const QString& groupId) {
			q->showProperties(groupId);
		});
}

QWidget* PagedTextDocument::Private::createSearchBar() {
	search = new SearchBar(q);
	search->hide();

	connect(search, &SearchBar::queryChanged, q, [this](const QString& text) {
		editor->setSearchQuery(text);
		// Диалог замены — второе представление того же поиска.
		if (replaceDialog && replaceDialog->isVisible()
			&& replaceDialog->query() != text) {
			replaceDialog->setQuery(text);
		}
	});
	connect(search, &SearchBar::previousRequested, q, [this] {
		editor->searchPrevious();
	});
	connect(search, &SearchBar::nextRequested, q, [this] {
		editor->searchNext();
	});
	connect(search, &SearchBar::closeRequested, q, [this] {
		if (searchButton) {
			searchButton->setChecked(false);
		}
	});
	// Кнопка настроек ведёт в группу «Параметры поиска» панели свойств.
	connect(search, &SearchBar::settingsRequested, q, [this] {
		auto context = q->context();
		auto* controller = DocumentsUiController::from(context);
		auto* window = controller ? controller->mainWindow() : nullptr;
		if (window) {
			window->showDocumentProperties(q, QStringLiteral("search"));
		}
	});

	return search;
}

void PagedTextDocument::Private::setSearchVisible(bool visible) {
	if (!searchBar) {
		return;
	}

	if (visible) {
		searchBar->show();
		search->focusSearch();
		if (searchButton) {
			const QSignalBlocker blocker(searchButton);
			searchButton->setChecked(true);
		}
		return;
	}

	searchBar->hide();
	editor->setSearchQuery(QString());
	editor->setFocus();
	if (searchButton) {
		const QSignalBlocker blocker(searchButton);
		searchButton->setChecked(false);
	}
}

void PagedTextDocument::Private::openBlockInEditor(int startLine, int endLine,
	bool includeMarkers) {
	if (!editor) {
		return;
	}

	const int first = includeMarkers ? startLine : startLine + 1;
	const int last = includeMarkers ? endLine : endLine - 1;
	if (first > last) {
		return;
	}

	QStringList lines;
	for (int line = first; line <= last; line++) {
		lines.append(editor->lineText(line));
	}

	QString language = editor->blockLanguage(startLine);
	if (language.isEmpty() && editor->highlightingLanguage()) {
		language = editor->highlightingLanguage()->info.id;
	}

	const QString blockText = lines.join(QLatin1Char('\n'));

	auto context = q->context();
	auto* controller = context ? context->commandController() : nullptr;
	if (!controller) {
		return;
	}

	const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	const QMap<QString, QString> arguments = {
		{ QStringLiteral("action"), QStringLiteral("create") },
		{ QStringLiteral("target"), QStringLiteral("text-editor") },
		{ QStringLiteral("id"), id },
		{ QStringLiteral("title"), includeMarkers
			? PagedTextDocument::tr("Блок %1–%2").arg(startLine + 1).arg(endLine + 1)
			: PagedTextDocument::tr("Блок %1–%2 (только вложение)")
				.arg(startLine + 1).arg(endLine + 1) },
		{ QStringLiteral("data"), blockText },
		{ QStringLiteral("language"), language },
		{ kBlockParentVariable, sessionId() },
		{ kBlockStartVariable, QString::number(startLine) },
		{ kBlockEndVariable, QString::number(endLine) },
		{ kBlockMarkersVariable, includeMarkers
			? QStringLiteral("1") : QStringLiteral("0") },
		{ kBlockHashVariable, textHash(blockText) },
	};
	if (!controller->executeCommand(QStringLiteral("documents"), arguments)) {
		controller->printError(
			PagedTextDocument::tr("Не удалось открыть блок в редакторе"));
	}
}

void PagedTextDocument::Private::showReplaceDialog() {
	if (!replaceDialog) {
		replaceDialog = new ReplaceDialog(editor, q);
		// Поиск диалога и общий поиск документа — одно состояние: строка
		// поиска документа получает тот же запрос, а редактор не запускает
		// вторую задачу, если запрос не изменился.
		replaceDialog->setSearchHandler([this](const QString& query) {
			if (search) {
				const QSignalBlocker blocker(search->input());
				search->input()->setText(query);
			}
			editor->setSearchQuery(query);
		});
	}

	// Строка поиска копируется из открытой строки документа, иначе берётся
	// последний выполненный запрос.
	const QString active = search && searchBar && !searchBar->isHidden()
		? search->input()->text() : editor->searchQuery();
	if (!active.isEmpty()) {
		replaceDialog->setQuery(active);
	}

	replaceDialog->show();
	replaceDialog->raise();
	replaceDialog->activateWindow();
}

void PagedTextDocument::Private::syncHighlightingCombo() {
	if (!highlightingCombo) {
		return;
	}

	const auto* current = editor->highlightingLanguage();
	const QSignalBlocker blocker(highlightingCombo);
	if (!current) {
		highlightingCombo->setCurrentIndex(-1);
		return;
	}
	for (int i = 0; i < highlightingCombo->count(); i++) {
		if (highlightingCombo->itemData(i).toString() == current->id()) {
			highlightingCombo->setCurrentIndex(i);
			return;
		}
	}
	highlightingCombo->setCurrentIndex(-1);
}

void PagedTextDocument::Private::updateFormatButton() {
	if (formatButton) {
		formatButton->setEnabled(!editor->isFormatting());
	}
}

void PagedTextDocument::Private::updateHighlightButton() {
	if (!highlightButton) {
		return;
	}
	const QSignalBlocker blocker(highlightButton);
	highlightButton->setEnabled(editor->highlightingLanguage() != nullptr);
	highlightButton->setChecked(editor->isHighlightingEnabled());
}

void PagedTextDocument::Private::updateEditButtons() {
	const bool readOnly = editor->isReadOnly();
	const bool ready = editor->lineCount() > 0;
	const bool hasSelection = editor->hasSelection();
	const bool attached = sharedBuffer != nullptr;
	const bool writable = editor->hasBufferWriteAccess();

	if (saveButton) {
		// Сохранять общий буфер может только его писатель; собственный
		// документ сохраняется и в режиме «только чтение».
		saveButton->setEnabled(editor->isModified()
			&& (!attached || writable));
	}
	if (undoButton) {
		undoButton->setEnabled(editor->canUndo() && !readOnly);
	}
	if (redoButton) {
		redoButton->setEnabled(editor->canRedo() && !readOnly);
	}
	if (cutButton) {
		cutButton->setEnabled(ready && !readOnly && hasSelection);
	}
	if (copyButton) {
		copyButton->setEnabled(ready);
	}
	if (pasteButton) {
		pasteButton->setEnabled(ready && !readOnly);
	}
	if (requestWriteAccessButton) {
		// Неэксклюзивное подключение: доступна только заявка на запись.
		requestWriteAccessButton->setVisible(attached && !writable);
		requestWriteAccessButton->setEnabled(attached && !writable);
	}
	if (releaseWriteAccessButton) {
		// Эксклюзивное подключение: доступен только возврат буфера.
		releaseWriteAccessButton->setVisible(attached && writable);
		releaseWriteAccessButton->setEnabled(attached && writable);
	}
}

void PagedTextDocument::Private::updateInfoLabels() {
	if (linesLabel) {
		linesLabel->setNum(editor->lineCount());
	}
	if (dirtyPagesLabel) {
		dirtyPagesLabel->setNum(editor->modifiedPageCount());
	}
	if (maxLineLabel) {
		maxLineLabel->setNum(editor->maxLineLength());
	}
	if (bufferLabel) {
		const auto megabytes = [](qint64 bytes) {
			return QString::number(bytes / (1024.0 * 1024.0), 'f', 1);
		};
		const QString limit = editor->memoryBudget() > 0
			? QStringLiteral("%1 МБ").arg(megabytes(editor->memoryBudget()))
			: PagedTextDocument::tr("без предела");
		bufferLabel->setText(QStringLiteral("%1 / %2")
			.arg(megabytes(editor->bufferedBytes()), limit));
	}
	if (spilledLabel) {
		spilledLabel->setNum(editor->spilledPageCount());
	}
	if (bufferModeLabel) {
		if (!sharedBuffer) {
			bufferModeLabel->setText(PagedTextDocument::tr("—"));
		}
		else {
			bufferModeLabel->setText(editor->hasBufferWriteAccess()
				? PagedTextDocument::tr("%1: запись").arg(sharedBufferName)
				: PagedTextDocument::tr("%1: только чтение").arg(sharedBufferName));
		}
	}
	if (statusLabel && !editor->isIndexing()) {
		if (sharedBuffer && !editor->hasBufferWriteAccess()) {
			statusLabel->setText(PagedTextDocument::tr(
				"Общий буфер занят: только чтение"));
		}
		else {
			statusLabel->setText(editor->isModified()
				? PagedTextDocument::tr("Есть несохранённые изменения")
				: PagedTextDocument::tr("Готово"));
		}
	}
}

void PagedTextDocument::Private::updateBufferAccess() {
	updateEditButtons();
	updateInfoLabels();
}

void PagedTextDocument::Private::attachSharedBuffer(
	const std::shared_ptr<ContextBuffer>& buffer, const QString& name) {
	if (!buffer) {
		return;
	}

	sharedBuffer = buffer;
	sharedBufferName = name;
	path = buffer->path();

	// Документ не знает о контексте буфера: редактору передаётся только
	// интерфейс IPagedTextBuffer, который реализует ContextBuffer.
	if (!editor->attachBuffer(buffer, /*requestWriteAccess*/ true)) {
		sharedBuffer.reset();
		sharedBufferName.clear();
		return;
	}

	q->setTitle(path.isEmpty()
		? PagedTextDocument::tr("Буфер: %1").arg(name)
		: QFileInfo(path).fileName());
	q->setModified(editor->isModified());
	syncEncodingLabel();
	syncHighlightingCombo();
	updateFormatButton();
	updateHighlightButton();
	updateBufferAccess();
	emit q->propertiesChanged();
}

void PagedTextDocument::Private::detachSharedBuffer() {
	if (!sharedBuffer) {
		return;
	}

	editor->detachBuffer();
	sharedBuffer.reset();
	sharedBufferName.clear();
	path.clear();
	q->setTitle(PagedTextDocument::tr("Без имени"));
	q->setModified(false);
	updateBufferAccess();
}

void PagedTextDocument::Private::refreshOpenMenu() {
	if (!openMenu) {
		return;
	}

	openMenu->clear();

	auto* fileAction = openMenu->addAction(
		PagedTextDocument::tr("Открыть файл…"));
	fileAction->setObjectName(QStringLiteral("PagedOpenFileAction"));
	connect(fileAction, &QAction::triggered, q, [this] {
		chooseOpenFile();
	});

	auto* recentMenu = openMenu->addMenu(
		PagedTextDocument::tr("Открыть заново"));
	recentMenu->setObjectName(QStringLiteral("PagedRecentFilesMenu"));
	const auto recent = cache ? cache->recentFiles() : QList<TextRecentFile>();
	if (recent.isEmpty()) {
		auto* empty = recentMenu->addAction(PagedTextDocument::tr("Нет файлов"));
		empty->setEnabled(false);
	}
	else {
		for (const auto& file : recent) {
			const QString label = file.title.isEmpty()
				? QFileInfo(file.path).fileName() : file.title;
			auto* action = recentMenu->addAction(label);
			action->setObjectName(QStringLiteral("PagedRecentFileAction"));
			action->setToolTip(file.path);
			action->setData(file.path);
			connect(action, &QAction::triggered, q, [this, path = file.path] {
				if (confirmDiscard()) {
					q->openFile(path);
				}
			});
		}
	}

	recentMenu->addSeparator();
	auto* editRecent = recentMenu->addAction(
		PagedTextDocument::tr("Редактировать список…"));
	editRecent->setObjectName(QStringLiteral("PagedEditRecentFilesAction"));
	connect(editRecent, &QAction::triggered, q, [this] {
		auto context = q->context();
		auto* controller = context ? context->commandController() : nullptr;
		if (!controller) {
			return;
		}
		const QMap<QString, QString> arguments = {
			{ QStringLiteral("action"), QStringLiteral("create") },
			{ QStringLiteral("target"), QStringLiteral("text-recent-files") },
			{ QStringLiteral("id"), QUuid::createUuid().toString(QUuid::WithoutBraces) },
		};
		if (!controller->executeCommand(QStringLiteral("documents"), arguments)) {
			controller->printError(
				PagedTextDocument::tr("Не удалось открыть список недавних файлов"));
		}
	});

	auto* bufferMenu = openMenu->addMenu(
		PagedTextDocument::tr("Открыть буфер"));
	bufferMenu->setObjectName(QStringLiteral("PagedOpenBufferMenu"));

	const QStringList names = q->context()
		? q->context()->bufferNames() : QStringList();
	if (names.isEmpty()) {
		auto* empty = bufferMenu->addAction(
			PagedTextDocument::tr("Буферов нет"));
		empty->setEnabled(false);
		return;
	}

	for (const QString& name : names) {
		auto* action = bufferMenu->addAction(name);
		action->setObjectName(QStringLiteral("PagedOpenBufferAction"));
		connect(action, &QAction::triggered, q, [this, name] {
			if (confirmDiscard()) {
				q->openBuffer(name);
			}
		});
	}
}

void PagedTextDocument::Private::chooseOpenFile() {
	const auto selected = QFileDialog::getOpenFileName(q,
		PagedTextDocument::tr("Открыть файл"), QDir::currentPath(),
		PagedTextDocument::tr("Все файлы (*.*)"));
	if (!selected.isEmpty() && confirmDiscard()) {
		q->openFile(selected);
	}
}

void PagedTextDocument::Private::chooseSaveAs() {
	const QString suggested = path.isEmpty()
		? QDir::current().filePath(q->title() + QStringLiteral(".txt"))
		: path;
	const QString selected = QFileDialog::getSaveFileName(q,
		PagedTextDocument::tr("Сохранить как"), suggested,
		PagedTextDocument::tr("Все файлы (*.*)"));
	if (selected.isEmpty()) {
		return;
	}

	if (!saveToPath(selected) && statusLabel) {
		statusLabel->setText(PagedTextDocument::tr("Не удалось сохранить файл"));
	}
}

void PagedTextDocument::Private::chooseSaveToBuffer() {
	if (!q->context()) {
		return;
	}

	const QStringList names = q->context()->bufferNames();
	int current = names.indexOf(sharedBufferName);
	if (current < 0) {
		current = 0;
	}

	bool accepted = false;
	const QString name = QInputDialog::getItem(q,
		PagedTextDocument::tr("Сохранить в другой буфер"),
		PagedTextDocument::tr("Имя буфера:"), names, current,
		/*editable*/ true, &accepted).trimmed();
	if (!accepted || name.isEmpty()) {
		return;
	}

	QString error;
	if (!q->saveToBuffer(name, &error)) {
		QMessageBox::warning(q,
			PagedTextDocument::tr("Сохранить в буфер"), error);
		return;
	}

	if (statusLabel) {
		statusLabel->setText(PagedTextDocument::tr(
			"Сохранено в буфер: %1").arg(name));
	}
}

void PagedTextDocument::Private::applyDataText(const QString& data) {
	// Текст из контекста — исходное содержимое документа: правок ещё нет,
	// поэтому вкладка не должна показывать несохранённые изменения.
	editor->setText(data);
	// Заголовок, заданный явно (`documents ... title=`), не подменяем.
	if (q->title().isEmpty()
		|| q->title() == PagedTextDocument::tr("Без имени")) {
		q->setTitle(PagedTextDocument::tr("Данные"));
	}
	q->setModified(false);
	updateEditButtons();
	updateInfoLabels();
	emit q->propertiesChanged();
}

bool PagedTextDocument::Private::persistData() {
	const QString text = editor->text();

	// Содержимое уже в контексте; фиксируем точку сохранения, чтобы вкладка
	// перестала показывать несохранённые изменения.
	q->setVariable(QStringLiteral("data"), text);
	editor->markContentSaved();
	q->setModified(false);
	if (cache) {
		cache->removeSession(sessionId());
	}
	if (statusLabel) {
		statusLabel->setText(PagedTextDocument::tr("Сохранено в data"));
	}

	if (auto context = q->context()) {
		context->fireEvent(CommandContext::documentSaveCompleteEvent());
	}

	updateEditButtons();
	updateInfoLabels();
	emit q->propertiesChanged();
	return true;
}

bool PagedTextDocument::Private::saveToPath(const QString& targetPath) {
	if (sharedBuffer && !editor->hasBufferWriteAccess()) {
		if (statusLabel) {
			statusLabel->setText(PagedTextDocument::tr(
				"Общий буфер занят другим писателем: сохранение недоступно"));
		}
		return false;
	}

	const bool wasShared = sharedBuffer != nullptr;
	const QString encoding = editor->encoding();

	// Для общего буфера редактор сначала пишет в буфер и переиндексирует
	// файл через его реализацию; затем документ отключается от контекста.
	if (!editor->saveAs(targetPath)) {
		return false;
	}

	if (wasShared) {
		path = targetPath;
		q->setVariable(QStringLiteral("path"), targetPath);
		q->setTitle(QFileInfo(targetPath).fileName());
		// Переход на собственный буфер сохраняет историю правок: отмена
		// после сохранения должна работать так же, как без общего буфера.
		editor->detachBufferToFile(targetPath, encoding);
		sharedBuffer.reset();
		sharedBufferName.clear();
		q->setModified(false);
		updateBufferAccess();
	}
	else {
		path = targetPath;
		q->setVariable(QStringLiteral("path"), targetPath);
		q->setTitle(QFileInfo(targetPath).fileName());
		q->setModified(false);
	}

	const QFileInfo savedInfo(targetPath);
	fileStampModified = savedInfo.lastModified();
	fileStampSize = savedInfo.size();
	syncEncodingLabel();
	updateEditButtons();
	updateInfoLabels();
	emit q->propertiesChanged();

	// Файл записан: восстанавливать из кеша нечего.
	if (cache) {
		cache->removeSession(sessionId());
		cache->recordRecentFile(targetPath, QFileInfo(targetPath).fileName());
	}

	if (auto context = q->context()) {
		context->fireEvent(CommandContext::documentSaveCompleteEvent());
	}
	return true;
}

void PagedTextDocument::Private::saveDocument() {
	q->save();
}

bool PagedTextDocument::Private::confirmDiscard() {
	// Читатель общего буфера не может потерять чужие правки: они остаются
	// в буфере и у писателя.
	if (sharedBuffer && !editor->hasBufferWriteAccess()) {
		return true;
	}

	if (!editor->isModified()) {
		return true;
	}

	const auto answer = QMessageBox::question(q,
		PagedTextDocument::tr("Несохранённые изменения"),
		PagedTextDocument::tr("В документе есть несохранённые изменения. "
			"Они будут потеряны. Продолжить?"),
		QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
	if (answer != QMessageBox::Yes) {
		return false;
	}

	// Правки осознанно отброшены: сессия не должна восстановиться при
	// следующем запуске.
	discarded = true;
	if (cache) {
		cache->removeSession(sessionId());
	}
	return true;
}

void PagedTextDocument::Private::applyTextDefaults() {
	const TextDocumentOptions options = TextDocumentOptions::fromContext(q->context());

	QFont font = editor->font();
	if (!options.fontFamily.isEmpty()) {
		font.setFamily(options.fontFamily);
		editor->setFont(font);
	}
	if (options.fontSize > 0) {
		editor->setFontSize(options.fontSize);
	}

	editor->setWordWrap(options.wordWrap);
	readingMode = options.readingMode;
	wordWrapBeforeReading = options.wordWrap;
	if (readingMode) {
		editor->setWordWrap(true);
	}
	editor->setFoldingEnabled(options.folding);
	editor->setNestedFoldingEnabled(options.nestedFolding);
	editor->setEmbeddedFoldingEnabled(options.embeddedFolding);
	editor->setBlockHighlightEnabled(options.blockHighlight);
	editor->setMemoryBudget(qint64(options.bufferLimitMb) * 1024 * 1024);
	editor->setTabWidth(options.tabSpaces);
	editor->setTabMode(options.tabEdit);
	editor->setSaveTabMode(options.tabSave);
	editor->setNavigationStrategy(
		navigationStrategies.strategy(options.navigation));

	// Глобальная кодировка — значение по умолчанию для нового документа.
	// У уже открытого документа с правками её не применяем: иначе
	// следующее сохранение закодировало бы файл не так, как он был открыт.
	if (!options.encoding.isEmpty() && !editor->isModified()) {
		editor->setEncoding(options.encoding);
	}

	syncWordWrap(editor->wordWrap());
	syncFontSize(editor->fontSize());
	syncEncodingLabel();
	updateInfoLabels();
}

void PagedTextDocument::Private::loadFoldTheme() {
	if (!editor) {
		return;
	}

	FoldTheme theme;
	const auto context = q->context();
	CommandController* controller = context ? context->commandController() : nullptr;
	Resources* resources = controller ? controller->resources() : nullptr;
	if (resources) {
		const auto themeDir = resources->Directories.get(QStringLiteral("path.theme"));
		if (themeDir) {
			theme = FoldTheme::loadFromThemeDirectory(themeDir->absolutePath());
		}
	}
	editor->setFoldTheme(theme);
}

void PagedTextDocument::Private::setupBlockLink() {
	blockParentSession.clear();
	blockStartLine = -1;
	blockEndLine = -1;
	blockExpectedHash.clear();
	blockIncludeMarkers = false;
	blockParent = nullptr;
	if (!q->context()) {
		return;
	}

	auto* controller = q->context()->commandController();
	auto* services = controller ? controller->services() : nullptr;
	blockLinks = services ? services->get<BlockLinkRegistry>() : nullptr;
	if (!blockLinks) {
		return;
	}

	const QString parentId = q->context()->variable(kBlockParentVariable).toString();
	if (parentId.isEmpty()) {
		// Это основной документ: редакторы блоков ищут его по id сессии.
		blockLinks->registerParent(sessionId(), q);
		return;
	}

	blockParentSession = parentId;
	blockStartLine = q->context()->variable(kBlockStartVariable).toInt();
	blockEndLine = q->context()->variable(kBlockEndVariable).toInt();
	const QString markers = q->context()->variable(kBlockMarkersVariable).toString();
	blockIncludeMarkers = markers == QLatin1String("1")
		|| markers.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0;
	blockExpectedHash = q->context()->variable(kBlockHashVariable).toString();

	if (blockLinkConnection) {
		QObject::disconnect(blockLinkConnection);
	}
	blockLinkConnection = QObject::connect(blockLinks, &BlockLinkRegistry::parentAvailable,
		q, [this, parentId](const QString& available) {
			if (available == parentId) {
				blockParent = blockLinks ? blockLinks->parent(parentId) : nullptr;
			}
		});
	blockParent = blockLinks->parent(parentId);
}

bool PagedTextDocument::Private::saveLinkedBlock() {
	if (!blockParent) {
		if (statusLabel) {
			statusLabel->setText(PagedTextDocument::tr(
				"Основной документ не открыт: блок нельзя сохранить"));
		}
		if (auto context = q->context()) {
			if (auto* controller = context->commandController()) {
				controller->printError(PagedTextDocument::tr(
					"Основной документ не открыт: сначала откройте файл, "
					"из которого был открыт блок"));
			}
		}
		return false;
	}

	const QString text = editor->text();
	QString error;
	if (!blockParent->replaceLinkedBlock(blockStartLine, blockEndLine,
		blockExpectedHash, text, blockIncludeMarkers, &error)) {
		if (statusLabel) {
			statusLabel->setText(error);
		}
		if (auto context = q->context()) {
			if (auto* controller = context->commandController()) {
				controller->printError(error);
			}
		}
		return false;
	}

	blockExpectedHash = textHash(text);
	const int newLines = qMax(1, editor->lineCount());
	blockEndLine = blockIncludeMarkers
		? blockStartLine + newLines - 1
		: blockStartLine + newLines + 1;
	if (auto context = q->context()) {
		context->setVariable(kBlockStartVariable, QString::number(blockStartLine));
		context->setVariable(kBlockEndVariable, QString::number(blockEndLine));
		context->setVariable(kBlockHashVariable, blockExpectedHash);
	}
	editor->markContentSaved();
	q->setModified(false);
	if (statusLabel) {
		statusLabel->setText(PagedTextDocument::tr(
			"Блок сохранён в основном документе"));
	}
	return true;
}

bool PagedTextDocument::replaceLinkedBlock(int startLine, int endLine,
	const QString& expectedHash, const QString& text, bool includeMarkers,
	QString* error) {
	if (!d->editor) {
		if (error) {
			*error = tr("Редактор недоступен");
		}
		return false;
	}
	if (!d->path.isEmpty()) {
		const QFileInfo info(d->path);
		if (!info.exists() || info.size() != d->fileStampSize
			|| info.lastModified() != d->fileStampModified) {
			if (error) {
				*error = tr("Файл изменён в другом редакторе. Перечитайте "
					"основной документ перед сохранением блока");
			}
			return false;
		}
	}
	if (startLine < 0 || endLine < startLine
		|| endLine >= d->editor->lineCount()) {
		if (error) {
			*error = tr("Блок вышел за пределы основного документа");
		}
		return false;
	}

	const int compareFirst = includeMarkers ? startLine : startLine + 1;
	const int compareLast = includeMarkers ? endLine : endLine - 1;
	QStringList current;
	for (int line = compareFirst; line <= compareLast; line++) {
		current.append(d->editor->lineText(line));
	}
	if (textHash(current.join(QLatin1Char('\n'))) != expectedHash) {
		if (error) {
			*error = tr("Блок изменён или смещён в основном документе. "
				"Откройте его заново, чтобы не испортить файл");
		}
		return false;
	}

	const int first = includeMarkers ? startLine : startLine + 1;
	const int last = includeMarkers ? endLine : endLine - 1;
	const int cursorLine = d->editor->cursorLine();
	const int cursorColumn = d->editor->cursorColumn();
	const int scroll = d->editor->verticalScrollBar()->value();

	bool applied = true;
	if (first > last) {
		// У блока нет внутренних строк: вставляем перед закрывающим тегом.
		if (!text.isEmpty()) {
			d->editor->setCursorPosition(startLine + 1, 0);
			applied = d->editor->insertText(text + QLatin1Char('\n'));
		}
	}
	else {
		d->editor->setCursorPosition(first, 0);
		d->editor->setCursorPosition(last, d->editor->lineText(last).size(), true);
		applied = text.isEmpty()
			? d->editor->deleteSelection() : d->editor->insertText(text);
	}
	if (!applied) {
		if (error) {
			*error = tr("Основной документ недоступен для записи");
		}
		return false;
	}

	const int maxLine = qMax(0, d->editor->lineCount() - 1);
	const int line = qBound(0, cursorLine, maxLine);
	const int column = qBound(0, cursorColumn,
		d->editor->lineText(line).size());
	d->editor->setCursorPosition(line, column);
	d->editor->verticalScrollBar()->setValue(scroll);
	d->scheduleAutosave();
	return true;
}

void PagedTextDocument::Private::applyRequestedLanguage() {
	if (!languages || !q->context()
		|| !q->context()->hasVariable(QStringLiteral("language"))) {
		return;
	}

	const QString id = q->context()->variable(QStringLiteral("language"))
		.toString().trimmed();
	const HighlightLanguage* language = id.isEmpty()
		? nullptr : languages->language(id);
	if (language) {
		editor->setHighlightingLanguage(language);
	}
}

void PagedTextDocument::Private::applyRequestedEditorFormat() {
	const auto context = q->context();
	if (!context || !editor) {
		return;
	}

	if (context->hasVariable(QStringLiteral("editor.font-size"))) {
		const int size = context->variable(QStringLiteral("editor.font-size")).toInt();
		if (size > 0) {
			editor->setFontSize(size);
		}
	}
	const auto booleanSetting = [&context](const char* name) -> std::optional<bool> {
		if (!context->hasVariable(QString::fromLatin1(name))) {
			return std::nullopt;
		}

		const auto value = context->variable(QString::fromLatin1(name));
		// Пустое значение — то же, что отсутствие: действует умолчание.
		if (value.metaType().id() == QMetaType::QString
			&& value.toString().isEmpty()) {
			return std::nullopt;
		}

		return value.toBool();
	};

	if (const auto enabled = booleanSetting("editor.word-wrap")) {
		editor->setWordWrap(*enabled);
	}
	if (const auto visible = booleanSetting("editor.line-numbers")) {
		editor->setLineNumbersVisible(*visible);
	}
	if (const auto folding = booleanSetting("editor.folding")) {
		editor->setFoldingEnabled(*folding);
	}
}

void PagedTextDocument::Private::syncEditorContextVariables() {
	const auto context = q->context();
	if (!context || !editor || attachingContext) {
		return;
	}

	// Внешний документ (FetchApi) читает эти переменные после сохранения:
	// формат и язык подсветки переносятся вместе с текстом.
	context->setVariable(QStringLiteral("editor.font-size"), editor->fontSize());
	context->setVariable(QStringLiteral("editor.word-wrap"), editor->wordWrap());
	context->setVariable(QStringLiteral("editor.line-numbers"),
		editor->lineNumbersVisible());
	context->setVariable(QStringLiteral("editor.folding"),
		editor->isFoldingEnabled());

	if (const auto* language = editor->highlightingLanguage()) {
		context->setVariable(QStringLiteral("language"), language->info.id);
	}
	else {
		context->removeVariable(QStringLiteral("language"));
	}
}

QString PagedTextDocument::Private::sessionId() const {
	const auto context = q->context();
	if (!context) {
		return QString();
	}

	// При восстановлении после перезапуска документ создаётся в другом
	// месте дерева контекстов: идентификатор сессии передаётся переменной
	// и важнее namespace.
	const auto restored = context->variable(QStringLiteral("text.session"));
	if (restored.isValid() && !restored.toString().isEmpty()) {
		return restored.toString();
	}

	return context->nameSpace();
}

void PagedTextDocument::Private::setupCache() {
	if (cache) {
		return;
	}

	const auto context = q->context();
	CommandController* controller = context ? context->commandController() : nullptr;
	auto* services = controller ? controller->services() : nullptr;
	if (!services) {
		return;
	}

	cache = services->get<TextCacheService>();
	if (!cache) {
		return;
	}

	// Страницы, не поместившиеся в память, уходят в базу, а не в temp.
	if (cache->defaultBufferStorage() == QLatin1String("database")
		&& cache->isDatabaseAvailable()) {
		editor->setSpillStore(cache->createSpillStore(sessionId()));
	}

	autosaveTimer = new QTimer(q);
	autosaveTimer->setSingleShot(true);
	autosaveTimer->setInterval(1200);
	QObject::connect(autosaveTimer, &QTimer::timeout, q, [this] {
		saveSessionNow();
	});

	// Перед завершением приложения сервисы ещё живы: сохраняем последнее
	// состояние, даже если таймер не успел сработать.
	if (auto* application = QCoreApplication::instance()) {
		QObject::connect(application, &QCoreApplication::aboutToQuit, q,
			[this] { saveSessionNow(true); });
	}
}

void PagedTextDocument::Private::scheduleAutosave() {
	if (!cache || restoring || discarded || closed || !autosaveTimer) {
		return;
	}
	// Пока файл индексируется или ждёт восстановления из кеша, состояние
	// модели ещё не готово: автосохранение перезаписало бы сессию пустым
	// буфером.
	if (editor && (editor->isIndexing() || cachedSession.has_value())) {
		return;
	}
	autosaveTimer->start();
}

void PagedTextDocument::Private::saveSessionNow(bool saveEvenIfClean) {
	if (!cache || restoring || discarded || closed || sharedBuffer) {
		return;
	}
	if (!editor || editor->isIndexing() || cachedSession.has_value()) {
		return;
	}

	// Порождаемый документ не восстанавливается отдельно: кеш-сессия ему
	// тоже не нужна. Заодно убираем возможную старую запись с этим id.
	if (!q->isRestorable()) {
		if (const QString staleId = sessionId(); !staleId.isEmpty()) {
			cache->removeSession(staleId);
		}
		return;
	}

	const QString id = sessionId();
	if (id.isEmpty()) {
		return;
	}

	// Чистый документ нечего восстанавливать: файл есть на диске, а
	// содержимое блока берётся из исходного документа.
	if (!saveEvenIfClean && !editor->isModified()) {
		cache->removeSession(id);
		return;
	}

	TextCacheSession session;
	session.id = id;
	session.path = path;
	session.encoding = editor->encoding();
	session.title = q->title();
	session.modified = editor->isModified();
	session.bufferState = editor->exportBufferState();
	session.historyState = editor->exportHistoryState();
	// Не затираем ранее сохранённую сессию неполным состоянием: например,
	// если выгруженная страница недоступна из хранилища.
	if (editor->isModified() && session.bufferState.isEmpty()) {
		return;
	}
	session.cursorLine = editor->cursorLine();
	session.cursorColumn = editor->cursorColumn();
	session.anchorLine = editor->cursorLine();
	session.anchorColumn = editor->cursorColumn();
	session.scroll = editor->verticalScrollBar()->value();
	session.blockParent = blockParentSession;
	session.blockStart = blockStartLine;
	session.blockEnd = blockEndLine;
	session.blockMarkers = blockIncludeMarkers;
	session.blockHash = blockExpectedHash;
	session.editorSettings = editorSettings();
	if (auto context = q->context()) {
		session.order = context->variable(QStringLiteral("text.session.order"), -1).toInt();
	}
	cache->saveSession(session);
}

void PagedTextDocument::Private::restoreCacheState(
	const TextCacheSession& session) {
	if (!editor) {
		return;
	}

	restoring = true;
	QString error;
	const bool restored = editor->restoreCachedState(session.bufferState,
		session.historyState, &error);
	if (restored) {
		applyEditorSettings(session.editorSettings);
		const int line = qBound(0, session.cursorLine,
			qMax(0, editor->lineCount() - 1));
		const int column = qBound(0, session.cursorColumn,
			editor->lineText(line).size());
		editor->setCursorPosition(line, column);
		editor->verticalScrollBar()->setValue(qMax(0, session.scroll));
		q->setModified(editor->isModified());
		syncEncodingLabel();
		syncHighlightingCombo();
		updateFormatButton();
		updateHighlightButton();
		updateEditButtons();
		updateInfoLabels();
		emit q->propertiesChanged();
	}
	else if (!error.isEmpty()) {
		qWarning() << "PagedTextDocument: не удалось восстановить сессию"
			<< session.id << error;
	}

	restoring = false;
	cachedSession.reset();

	if (restored) {
		// Восстановление — не повод сразу писать то же состояние обратно.
		scheduleAutosave();
	}
}

QByteArray PagedTextDocument::Private::editorSettings() const {
	if (!editor) {
		return {};
	}

	QVariantMap settings;
	if (const auto* language = editor->highlightingLanguage()) {
		settings.insert(QStringLiteral("language"), language->info.id);
	}
	settings.insert(QStringLiteral("fontSize"), editor->fontSize());
	settings.insert(QStringLiteral("memoryBudget"), editor->memoryBudget());
	settings.insert(QStringLiteral("wordWrap"), editor->wordWrap());
	settings.insert(QStringLiteral("reading"), readingMode);
	settings.insert(QStringLiteral("lineNumbers"), editor->lineNumbersVisible());
	settings.insert(QStringLiteral("cursorLineHighlight"),
		editor->isCursorLineHighlightEnabled());
	settings.insert(QStringLiteral("folding"), editor->isFoldingEnabled());
	settings.insert(QStringLiteral("nestedFolding"),
		editor->isNestedFoldingEnabled());
	settings.insert(QStringLiteral("embeddedFolding"),
		editor->isEmbeddedFoldingEnabled());
	settings.insert(QStringLiteral("blockHighlight"),
		editor->isBlockHighlightEnabled());
	return QJsonDocument(QJsonObject::fromVariantMap(settings))
		.toJson(QJsonDocument::Compact);
}

void PagedTextDocument::Private::applyEditorSettings(const QByteArray& settings) {
	if (settings.isEmpty() || !editor) {
		return;
	}

	const QJsonDocument document = QJsonDocument::fromJson(settings);
	if (!document.isObject()) {
		return;
	}
	const QVariantMap values = document.object().toVariantMap();
	if (values.isEmpty()) {
		return;
	}

	const auto boolean = [&values](const char* key, bool fallback) {
		return values.value(QString::fromLatin1(key), fallback).toBool();
	};

	const QString languageId = values.value(QStringLiteral("language")).toString();
	if (languages && !languageId.isEmpty()) {
		if (const HighlightLanguage* language = languages->language(languageId)) {
			editor->setHighlightingLanguage(language);
		}
	}

	// При заданном общем размере шрифта он важнее сохранённого в сессии.
	const int globalFontSize = TextDocumentOptions::fromContext(q->context()).fontSize;
	const int fontSize = globalFontSize > 0 ? globalFontSize
		: values.value(QStringLiteral("fontSize"), editor->fontSize()).toInt();
	if (fontSize > 0) {
		editor->setFontSize(fontSize);
	}
	const qint64 budget = values.value(QStringLiteral("memoryBudget"),
		editor->memoryBudget()).toLongLong();
	editor->setMemoryBudget(budget);

	readingMode = boolean("reading", readingMode);
	wordWrapBeforeReading = boolean("wordWrap", editor->wordWrap());
	editor->setWordWrap(readingMode ? true : wordWrapBeforeReading);
	applyReadingMode();

	editor->setLineNumbersVisible(boolean("lineNumbers",
		editor->lineNumbersVisible()));
	editor->setCursorLineHighlightEnabled(boolean("cursorLineHighlight",
		editor->isCursorLineHighlightEnabled()));

	editor->setFoldingEnabled(boolean("folding", editor->isFoldingEnabled()));
	editor->setNestedFoldingEnabled(boolean("nestedFolding",
		editor->isNestedFoldingEnabled()));
	editor->setEmbeddedFoldingEnabled(boolean("embeddedFolding",
		editor->isEmbeddedFoldingEnabled()));
	editor->setBlockHighlightEnabled(boolean("blockHighlight",
		editor->isBlockHighlightEnabled()));

	syncFontSize(editor->fontSize());
	syncWordWrap(editor->wordWrap());
	syncHighlightingCombo();
	if (lineNumbersCheck) {
		const QSignalBlocker blocker(lineNumbersCheck);
		lineNumbersCheck->setChecked(editor->lineNumbersVisible());
	}
	if (cursorLineHighlightCheck) {
		const QSignalBlocker blocker(cursorLineHighlightCheck);
		cursorLineHighlightCheck->setChecked(
			editor->isCursorLineHighlightEnabled());
	}
	if (readingCheck) {
		const QSignalBlocker blocker(readingCheck);
		readingCheck->setChecked(readingMode);
	}
	if (foldCheck) {
		const QSignalBlocker blocker(foldCheck);
		foldCheck->setChecked(editor->isFoldingEnabled());
	}
	if (nestedCheck) {
		const QSignalBlocker blocker(nestedCheck);
		nestedCheck->setChecked(editor->isNestedFoldingEnabled());
	}
	if (embeddedCheck) {
		const QSignalBlocker blocker(embeddedCheck);
		embeddedCheck->setChecked(editor->isEmbeddedFoldingEnabled());
	}
	if (blockHighlightCheck) {
		const QSignalBlocker blocker(blockHighlightCheck);
		blockHighlightCheck->setChecked(editor->isBlockHighlightEnabled());
	}
	updateFormatButton();
	updateHighlightButton();
	updateEditButtons();
}

void PagedTextDocument::Private::loadReadingTheme() {
	ReadingLayoutTheme theme;
	const auto context = q->context();
	CommandController* controller = context ? context->commandController() : nullptr;
	Resources* resources = controller ? controller->resources() : nullptr;
	if (resources) {
		const auto themeDir = resources->Directories.get(QStringLiteral("path.theme"));
		if (themeDir) {
			theme = ReadingLayoutTheme::loadFromThemeDirectory(themeDir->absolutePath());
		}
	}

	readingMargins = theme.contentMargins();
	readingMaxWidth = theme.contentMaxWidth();
	applyReadingMode();
}

void PagedTextDocument::Private::applyReadingMode() {
	if (!editor) {
		return;
	}

	if (readingMode) {
		editor->setContentMargins(readingMargins);
		editor->setContentMaxWidth(readingMaxWidth);
	}
	else {
		editor->setContentMargins(QMargins());
		editor->setContentMaxWidth(0);
	}
}

void PagedTextDocument::Private::formatDocument() {
	if (!editor->canFormat()) {
		QMessageBox::warning(q, PagedTextDocument::tr("Форматирование"),
			PagedTextDocument::tr("Для текущего языка форматирование недоступно."));
		return;
	}

	// Форматирование читает и перезаписывает файл целиком: для больших
	// файлов предупреждаем до запуска.
	constexpr qint64 kLargeFileBytes = 5 * 1024 * 1024;
	if (editor->fileSize() > kLargeFileBytes) {
		QMessageBox box(q);
		box.setIcon(QMessageBox::Warning);
		box.setWindowTitle(PagedTextDocument::tr("Форматирование"));
		box.setText(PagedTextDocument::tr(
			"Файл имеет размер %1 МБ. Форматирование прочитает его целиком "
			"и может занять заметное время.")
			.arg(QString::number(editor->fileSize() / (1024.0 * 1024.0), 'f', 1)));
		box.setInformativeText(PagedTextDocument::tr("Продолжить?"));
		auto* ok = box.addButton(PagedTextDocument::tr("Ok"), QMessageBox::AcceptRole);
		auto* cancel = box.addButton(PagedTextDocument::tr("Отмена"),
			QMessageBox::RejectRole);
		box.setDefaultButton(cancel);
		box.exec();
		if (box.clickedButton() != ok) {
			return;
		}
	}

	editor->formatDocument();
}

void PagedTextDocument::Private::syncEncodingLabel() {
	if (pathField) {
		pathField->setText(path.isEmpty()
			? QString() : QDir::toNativeSeparators(path));
	}

	if (!encodingLabel) {
		return;
	}

	QString title = editor->encoding();
	for (const auto& info : availableEditorEncodings()) {
		if (info.name == editor->encoding()) {
			title = info.title;
			break;
		}
	}
	if (encodingLabel) {
		encodingLabel->setText(title);
	}
}

void PagedTextDocument::Private::syncFontSize(int size) {
	if (!fontSizeCombo) {
		return;
	}

	int index = fontSizeCombo->findData(size);
	if (index < 0) {
		int insertAt = 0;
		for (int i = 0; i < fontSizeCombo->count(); i++) {
			if (fontSizeCombo->itemData(i).toInt() < size) {
				insertAt = i + 1;
			}
		}
		fontSizeCombo->insertItem(insertAt, QString::number(size), size);
		index = insertAt;
	}

	const QSignalBlocker blocker(fontSizeCombo);
	fontSizeCombo->setCurrentIndex(index);
}

void PagedTextDocument::Private::syncWordWrap(bool enabled) {
	if (wordWrapCheck) {
		const QSignalBlocker blocker(wordWrapCheck);
		wordWrapCheck->setChecked(enabled);
	}
}


void PagedTextDocument::Private::showEncodingDialog() {
	const QString hint = path.isEmpty()
		? PagedTextDocument::tr("Файл не задан.")
		: PagedTextDocument::tr("Файл: %1").arg(QDir::toNativeSeparators(path));

	EncodingDialog dialog(editor->encoding(), hint, /*allowResave*/ false, q);
	if (dialog.exec() != QDialog::Accepted) {
		return;
	}

	const QString encoding = dialog.selectedEncoding();
	if (encoding.isEmpty() || encoding == editor->encoding()) {
		return;
	}

	// Смена кодировки работает и при несохранённых правках: неправленые
	// страницы перечитываются в новой кодировке, а правки остаются текстом
	// в памяти. Сохранение перед этим больше не требуется.
	if (!editor->setEncoding(encoding)) {
		if (editor->hasAttachedBuffer()) {
			QMessageBox::warning(q, PagedTextDocument::tr("Кодировка"),
				PagedTextDocument::tr("Кодировка общего буфера задаётся его "
					"источником: в документе её сменить нельзя."));
		}
		return;
	}

	syncEncodingLabel();
	updateInfoLabels();
}

PagedTextDocument::PagedTextDocument(QWidget* parent)
	: PagedTextDocument(nullptr, nullptr, parent) {
}

PagedTextDocument::PagedTextDocument(const LanguageService* languages,
	FormatterPluginManager* formatters, QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	d->languages = languages;
	d->formatters = formatters;
	d->editor = new PagedTextEditor(this);
	d->editor->setLanguageService(languages);
	d->editor->setFormatterManager(formatters);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	d->createRibbon();
	d->updateHighlightButton();
	d->updateFormatButton();
	d->updateEditButtons();
	layout->addWidget(d->ribbon, 0);
	layout->addWidget(d->editor, 1);

	// Строка поиска — внизу, под редактором: она не сдвигает текст при
	// открытии и выглядит одинаково во всех документах.
	d->searchBar = d->createSearchBar();
	layout->addWidget(d->searchBar, 0);

	// Ctrl+F из редактора (в т.ч. при фокусе в тексте) показывает панель
	// поиска: редактор не знает о ней и только сообщает о нажатии.
	connect(d->editor, &PagedTextEditor::findRequested, this, [this] {
		d->setSearchVisible(true);
	});

	connect(d->editor, &PagedTextEditor::lineCountChanged, this, [this](int lines) {
		if (d->linesLabel) {
			d->linesLabel->setNum(lines);
		}
	});
	connect(d->editor, &PagedTextEditor::indexingFinished, this,
		[this](bool success, const QString& errorMessage) {
			if (d->statusLabel) {
				d->statusLabel->setText(success ? tr("Готово") : errorMessage);
			}
			if (success && !d->path.isEmpty()) {
				setTitle(QFileInfo(d->path).fileName());
			}
			if (d->linesLabel) {
				d->linesLabel->setNum(d->editor->lineCount());
			}
			if (d->maxLineLabel) {
				d->maxLineLabel->setNum(d->editor->maxLineLength());
			}
			if (d->sizeLabel) {
				d->sizeLabel->setText(QStringLiteral("%1 МБ").arg(
					QString::number(d->editor->fileSize() / (1024.0 * 1024.0), 'f', 1)));
			}
			d->updateFormatButton();
			d->updateHighlightButton();
			d->updateEditButtons();
			d->updateInfoLabels();

			// Файл проиндексирован — можно наложить несохранённое состояние
			// из кеша (если документ восстанавливается после перезапуска).
			if (success && d->cachedSession
				&& d->cachedSession->path == d->editor->filePath()) {
				d->restoreCacheState(*d->cachedSession);
			}
		});
	connect(d->editor, &PagedTextEditor::contentChanged, this,
		[this] { d->scheduleAutosave(); });
	connect(d->editor, &PagedTextEditor::modifiedChanged, this,
		[this](bool) { d->scheduleAutosave(); });
	connect(d->editor, &PagedTextEditor::cursorPositionChanged, this,
		[this](int line, int column) {
			d->scheduleAutosave();
			if (d->cursorLabel) {
				d->cursorLabel->setText(QStringLiteral("%1:%2")
					.arg(line + 1).arg(column + 1));
			}
			// Кнопки «Вырезать»/«Копировать» зависят от выделения.
			d->updateEditButtons();
		});
	connect(d->editor, &PagedTextEditor::modifiedChanged, this, [this](bool modified) {
		setModified(modified);
		d->updateEditButtons();
		d->updateInfoLabels();
	});
	connect(d->editor, &PagedTextEditor::bufferWriteAccessChanged, this,
		[this](bool) {
			d->updateBufferAccess();
			emit propertiesChanged();
		});
	connect(d->editor, &PagedTextEditor::undoAvailableChanged, this, [this](bool) {
		d->updateEditButtons();
	});
	connect(d->editor, &PagedTextEditor::redoAvailableChanged, this, [this](bool) {
		d->updateEditButtons();
	});
	connect(d->editor, &PagedTextEditor::saved, this,
		[this](const QString&, bool success, const QString& errorMessage) {
			if (!success) {
				QMessageBox::warning(this, tr("Сохранение файла"), errorMessage);
			}
			d->updateEditButtons();
			emit propertiesChanged();
		});
	connect(d->editor, &PagedTextEditor::bufferSpilled, this, [this](int pages) {
		d->updateInfoLabels();
		if (d->statusLabel && pages > 0) {
			d->statusLabel->setText(tr("Буфер выгружен во временный файл: %1 стр.")
				.arg(pages));
		}
	});
	connect(d->editor, &PagedTextEditor::searchCountChanged, this, [this](int count) {
		if (!d->search) {
			return;
		}

		if (count < 0) {
			d->search->setBusy();
			return;
		}
		d->search->setCounter(d->editor->currentSearchIndex(), count);
	});
	connect(d->editor, &PagedTextEditor::searchProgressChanged, this,
		[this](int count) {
			if (d->search) {
				d->search->setCounter(-1, count);
			}
		});
	connect(d->editor, &PagedTextEditor::searchCurrentChanged, this,
		[this](int current, int total) {
			if (d->search) {
				d->search->setCounter(current, total);
			}
		});
	connect(d->editor, &PagedTextEditor::fontSizeChanged, this, [this](int size) {
		d->syncFontSize(size);
		d->syncEditorContextVariables();
	});
	connect(d->editor, &PagedTextEditor::wordWrapChanged, this, [this](bool enabled) {
		d->syncWordWrap(enabled);
		d->syncEditorContextVariables();
	});
	connect(d->editor, &PagedTextEditor::lineNumbersVisibleChanged, this,
		[this](bool visible) {
			if (d->lineNumbersCheck) {
				const QSignalBlocker blocker(d->lineNumbersCheck);
				d->lineNumbersCheck->setChecked(visible);
			}
			d->syncEditorContextVariables();
		});
	connect(d->editor, &PagedTextEditor::cursorLineHighlightEnabledChanged, this,
		[this](bool enabled) {
			if (d->cursorLineHighlightCheck) {
				const QSignalBlocker blocker(d->cursorLineHighlightCheck);
				d->cursorLineHighlightCheck->setChecked(enabled);
			}
		});
	connect(d->editor, &PagedTextEditor::openBlockRequested, this,
		[this](int startLine, int endLine, bool includeMarkers) {
			d->openBlockInEditor(startLine, endLine, includeMarkers);
		});
	connect(d->editor, &PagedTextEditor::highlightingChanged, this, [this] {
		d->syncHighlightingCombo();
		d->updateFormatButton();
		d->updateHighlightButton();
		d->syncEditorContextVariables();
	});
	connect(d->editor, &PagedTextEditor::highlightingEnabledChanged, this,
		[this](bool) {
			d->updateHighlightButton();
		});
	connect(d->editor, &PagedTextEditor::foldingEnabledChanged, this,
		[this](bool) {
			d->syncEditorContextVariables();
		});
	connect(d->editor, &PagedTextEditor::formattingStarted, this, [this] {
		d->updateFormatButton();
		if (d->statusLabel) {
			d->statusLabel->setText(tr("Форматирование…"));
		}
	});
	connect(d->editor, &PagedTextEditor::formattingFinished, this, [this](bool) {
		d->updateFormatButton();
		if (d->statusLabel) {
			d->statusLabel->setText(tr("Готово"));
		}
	});
	connect(d->editor, &PagedTextEditor::formattingFailed, this,
		[this](const QString& errorMessage) {
			d->updateFormatButton();
			if (d->statusLabel) {
				d->statusLabel->setText(errorMessage);
			}
			QMessageBox::warning(this, tr("Форматирование"), errorMessage);
		});

	setFocusProxy(d->editor);
	setTitle(tr("Без имени"));
	d->updateBufferAccess();
}

PagedTextDocument::~PagedTextDocument() {
	// Последний шанс сохранить именно несохранённое состояние: таймер мог
	// ещё не сработать. Чистый документ не возвращаем в сессии — иначе
	// вручную закрытая вкладка снова открывалась бы после перезапуска.
	if (d->cache && !d->restoring && !d->discarded && !d->closed
		&& d->editor && d->editor->isModified()) {
		d->saveSessionNow();
	}
	if (d->blockLinks && d->blockParentSession.isEmpty()) {
		d->blockLinks->unregisterParent(d->sessionId(), this);
	}
}

PagedTextEditor* PagedTextDocument::editor() const {
	return d->editor;
}

QString PagedTextDocument::contentType() const {
	return d->editor ? d->editor->contentType() : QString();
}

bool PagedTextDocument::setContentType(const QString& contentType) {
	return d->editor && d->editor->setContentType(contentType);
}

QWidget* PagedTextDocument::createPropertiesEditor(QWidget* parent) {
	auto* widget = new QWidget(parent);
	auto* form = new QFormLayout(widget);

	// Путь показывается сокращённо (эллипсис по центру), полный доступен
	// в подсказке и по кнопке копирования: длинный путь не растягивает
	// панель свойств по горизонтали.
	d->pathField = new ElidedPathField(widget);
	d->pathField->setObjectName(QStringLiteral("PagedDocumentPath"));
	d->pathField->setHint(tr("Путь к файлу документа"));
	d->pathField->setText(d->path.isEmpty()
		? QString() : QDir::toNativeSeparators(d->path));

	d->encodingLabel = new QLabel(widget);
	d->syncEncodingLabel();

	auto* encodingRow = new QWidget(widget);
	auto* encodingLayout = new QHBoxLayout(encodingRow);
	encodingLayout->setContentsMargins(0, 0, 0, 0);
	encodingLayout->setSpacing(4);
	encodingLayout->addWidget(d->encodingLabel, 1);

	auto* encodingButton = new QToolButton(encodingRow);
	encodingButton->setObjectName(QStringLiteral("PagedEncodingButton"));
	encodingButton->setText(QStringLiteral("…"));
	encodingButton->setToolTip(tr("Выбрать кодировку"));
	encodingLayout->addWidget(encodingButton);
	connect(encodingButton, &QToolButton::clicked, this, [this] {
		d->showEncodingDialog();
	});

	if (d->languages) {
		d->highlightingCombo = new QComboBox(widget);
		d->highlightingCombo->setObjectName(QStringLiteral("PagedHighlightingCombo"));
		d->highlightingCombo->setToolTip(tr("Язык подсветки документа"));

		QList<QPair<QString, QString>> items;
		for (const auto* language : d->languages->languages()) {
			const auto& info = language->info;
			if (info.mimeType.isEmpty()) {
				continue;
			}
			items.append({ info.name.isEmpty() ? info.id : info.name, info.id });
		}
		std::sort(items.begin(), items.end(), [](const auto& left, const auto& right) {
			return left.first.localeAwareCompare(right.first) < 0;
		});
		for (const auto& item : items) {
			d->highlightingCombo->addItem(item.first, item.second);
		}

		connect(d->highlightingCombo, &QComboBox::currentIndexChanged, this,
			[this](int index) {
				if (!d->highlightingCombo || index < 0) {
					return;
				}
				const auto id = d->highlightingCombo->itemData(index).toString();
				const auto* language = d->languages ? d->languages->language(id) : nullptr;
				d->editor->setHighlightingLanguage(language);
				d->editor->setHighlightingEnabled(language != nullptr);
				d->updateHighlightButton();
				d->updateFormatButton();
			});
		d->syncHighlightingCombo();
	}

	form->addRow(tr("Файл:"), d->pathField);
	if (d->highlightingCombo) {
		form->addRow(tr("Язык:"), d->highlightingCombo);
	}
	form->addRow(tr("Кодировка:"), encodingRow);

	// Общие параметры редактора строит единый билдер: одинаковые подписи,
	// глифы и внешний вид у редактора кода и просмотрщика.
	EditorSettingsBuilder settings(widget);
	d->fontSizeCombo = settings.addFontSizeRow(form, d->editor->fontSize(),
		[this](int size) {
			d->editor->setFontSize(size);
		});
	d->wordWrapCheck = settings.addLineWrapRow(form,
		d->editor->wordWrap(), [this](bool checked) {
			d->editor->setWordWrap(checked);
		});
	d->lineNumbersCheck = settings.addLineNumbersRow(form,
		QStringLiteral("PagedLineNumbers"), d->editor->lineNumbersVisible(),
		[this](bool checked) {
			d->editor->setLineNumbersVisible(checked);
		});

	// Режим чтения: поля и максимальная ширина колонки из темы. Тот же вид,
	// что у просмотра узлов SystemRouter; перенос строк включается на время
	// режима и возвращается к прежнему значению при выключении.
	d->readingCheck = new QCheckBox(widget);
	d->readingCheck->setObjectName(QStringLiteral("PagedReadingMode"));
	d->readingCheck->setToolTip(tr(
		"Читать документ колонкой: отступы слева и справа и максимальная "
		"ширина из темы (assets/themes/<тема>/reading.yaml)"));
	d->readingCheck->setChecked(d->readingMode);
	connect(d->readingCheck, &QCheckBox::toggled, this, [this](bool checked) {
		if (d->readingMode == checked) {
			return;
		}

		d->readingMode = checked;
		if (checked) {
			d->wordWrapBeforeReading = d->editor->wordWrap();
			d->editor->setWordWrap(true);
		}
		else {
			d->editor->setWordWrap(d->wordWrapBeforeReading);
		}
		d->applyReadingMode();
	});
	form->addRow(tr("Режим чтения:"), d->readingCheck);

	d->cursorLineHighlightCheck = new QCheckBox(widget);
	d->cursorLineHighlightCheck->setObjectName(QStringLiteral("PagedCursorLineHighlight"));
	d->cursorLineHighlightCheck->setToolTip(tr(
		"Подсвечивать строки, на которых стоят курсоры"));
	d->cursorLineHighlightCheck->setChecked(
		d->editor->isCursorLineHighlightEnabled());
	connect(d->cursorLineHighlightCheck, &QCheckBox::toggled, this,
		[this](bool checked) {
			d->editor->setCursorLineHighlightEnabled(checked);
		});
	form->addRow(tr("Подсветка строк с курсорами:"), d->cursorLineHighlightCheck);

	// Предел памяти под изменённые страницы: при превышении они уходят во
	// временный файл в системном каталоге temp.
	auto* bufferLimit = new QSpinBox(widget);
	bufferLimit->setObjectName(QStringLiteral("PagedBufferLimit"));
	bufferLimit->setRange(0, 65536);
	bufferLimit->setSpecialValueText(tr("без предела"));
	bufferLimit->setSuffix(tr(" МБ"));
	bufferLimit->setToolTip(tr("Сколько памяти отводится под изменённые страницы. "
		"При превышении они выгружаются во временный файл, который удаляется "
		"вместе с документом"));
	bufferLimit->setValue(d->editor->memoryBudget() > 0
		? int(d->editor->memoryBudget() / (1024 * 1024)) : 0);
	connect(bufferLimit, &QSpinBox::valueChanged, this, [this](int megabytes) {
		d->editor->setMemoryBudget(megabytes <= 0
			? 0 : qint64(megabytes) * 1024 * 1024);
		d->updateInfoLabels();
	});
	form->addRow(tr("Предел буфера:"), bufferLimit);
	return widget;
}
QWidget* PagedTextDocument::Private::createInfoWidget(QWidget* parent) {
	auto* widget = new QWidget(parent);
	auto* form = new QFormLayout(widget);
	form->setContentsMargins(0, 0, 0, 0);

	linesLabel = new QLabel(QString::number(editor->lineCount()), widget);
	cursorLabel = new QLabel(QStringLiteral("%1:%2")
		.arg(editor->cursorLine() + 1).arg(editor->cursorColumn() + 1), widget);
	maxLineLabel = new QLabel(QString::number(editor->maxLineLength()), widget);
	sizeLabel = new QLabel(QStringLiteral("%1 МБ")
		.arg(QString::number(editor->fileSize() / (1024.0 * 1024.0), 'f', 1)), widget);
	bufferModeLabel = new QLabel(widget);
	statusLabel = new QLabel(editor->isIndexing() ? PagedTextDocument::tr("Индексация…")
		: PagedTextDocument::tr("Готово"), widget);
	dirtyPagesLabel = new QLabel(QString::number(editor->modifiedPageCount()), widget);
	bufferLabel = new QLabel(widget);
	spilledLabel = new QLabel(QString::number(editor->spilledPageCount()), widget);

	form->addRow(PagedTextDocument::tr("Строк:"), linesLabel);
	form->addRow(PagedTextDocument::tr("Самая длинная строка:"), maxLineLabel);
	form->addRow(PagedTextDocument::tr("Размер файла:"), sizeLabel);
	form->addRow(PagedTextDocument::tr("Общий буфер:"), bufferModeLabel);
	form->addRow(PagedTextDocument::tr("Курсор:"), cursorLabel);
	form->addRow(PagedTextDocument::tr("Изменённых страниц:"), dirtyPagesLabel);
	form->addRow(PagedTextDocument::tr("Буфер памяти:"), bufferLabel);
	form->addRow(PagedTextDocument::tr("Во временном файле:"), spilledLabel);
	form->addRow(PagedTextDocument::tr("Состояние:"), statusLabel);
	updateInfoLabels();
	return widget;
}

QList<DocumentPropertyGroup> PagedTextDocument::createPropertyGroups(QWidget* parent) {
	DocumentPropertyGroup info;
	info.id = QStringLiteral("info");
	info.title = tr("Информация о документе");
	info.expanded = true;
	info.editor = d->createInfoWidget(parent);

	DocumentPropertyGroup search;
	search.id = QStringLiteral("search");
	search.title = tr("Параметры поиска");
	search.expanded = false;

	auto* editor = new QWidget(parent);
	auto* layout = new QVBoxLayout(editor);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(4);

	d->caseSensitiveCheck = new QCheckBox(tr("Учитывать регистр"), editor);
	d->caseSensitiveCheck->setObjectName(QStringLiteral("PagedSearchCaseSensitive"));
	d->caseSensitiveCheck->setChecked(d->editor->searchCaseSensitive());
	connect(d->caseSensitiveCheck, &QCheckBox::toggled, this, [this](bool checked) {
		d->editor->setSearchCaseSensitive(checked);
	});
	layout->addWidget(d->caseSensitiveCheck);

	auto* hint = new QLabel(tr("Поиск по подстроке, только по видимым строкам "
		"подсвечиваются совпадения; счётчик считается по всему файлу."), editor);
	hint->setWordWrap(true);
	hint->setObjectName(QStringLiteral("PagedSearchHint"));
	layout->addWidget(hint);
	layout->addStretch();

	search.editor = editor;

	DocumentPropertyGroup blocks;
	blocks.id = QStringLiteral("blocks");
	blocks.title = tr("Блоки текста");
	blocks.expanded = false;

	auto* blocksEditor = new QWidget(parent);
	auto* blocksLayout = new QVBoxLayout(blocksEditor);
	blocksLayout->setContentsMargins(0, 0, 0, 0);
	blocksLayout->setSpacing(4);

	d->foldCheck = new QCheckBox(tr("Сворачивать блоки"), blocksEditor);
	d->foldCheck->setObjectName(QStringLiteral("PagedFoldBlocks"));
	d->foldCheck->setChecked(d->editor->isFoldingEnabled());
	d->foldCheck->setToolTip(tr("Многострочные блоки языка сворачиваются "
		"кнопками слева от текста"));
	connect(d->foldCheck, &QCheckBox::toggled, this, [this](bool checked) {
		d->editor->setFoldingEnabled(checked);
	});
	blocksLayout->addWidget(d->foldCheck);

	d->nestedCheck = new QCheckBox(
		tr("Показывать вложенные блоки"), blocksEditor);
	d->nestedCheck->setObjectName(QStringLiteral("PagedNestedFolding"));
	d->nestedCheck->setToolTip(tr("Сворачивать не только внешний блок, но и "
		"вложенные в него"));
	d->nestedCheck->setChecked(d->editor->isNestedFoldingEnabled());
	connect(d->nestedCheck, &QCheckBox::toggled, this, [this](bool checked) {
		d->editor->setNestedFoldingEnabled(checked);
	});
	blocksLayout->addWidget(d->nestedCheck);

	d->embeddedCheck = new QCheckBox(
		tr("CSS/JavaScript внутри HTML"), blocksEditor);
	d->embeddedCheck->setObjectName(QStringLiteral("PagedEmbeddedFolding"));
	d->embeddedCheck->setToolTip(tr("Искать блоки CSS и JavaScript внутри "
		"HTML-документа и сворачивать их"));
	d->embeddedCheck->setChecked(d->editor->isEmbeddedFoldingEnabled());
	connect(d->embeddedCheck, &QCheckBox::toggled, this, [this](bool checked) {
		d->editor->setEmbeddedFoldingEnabled(checked);
	});
	blocksLayout->addWidget(d->embeddedCheck);

	d->blockHighlightCheck = new QCheckBox(
		tr("Подсвечивать блок под курсором"), blocksEditor);
	d->blockHighlightCheck->setObjectName(QStringLiteral("PagedBlockHighlight"));
	d->blockHighlightCheck->setToolTip(tr("Подсвечивать весь блок, в котором "
		"стоит курсор; работает при одном курсоре"));
	d->blockHighlightCheck->setChecked(d->editor->isBlockHighlightEnabled());
	connect(d->blockHighlightCheck, &QCheckBox::toggled, this,
		[this](bool checked) {
			d->editor->setBlockHighlightEnabled(checked);
		});
	blocksLayout->addWidget(d->blockHighlightCheck);

	auto* blocksHint = new QLabel(tr("Слева от блока — кнопка меню и кнопка "
		"сворачивания; у свёрнутого блока остаётся только «развернуть»."),
		blocksEditor);
	blocksHint->setWordWrap(true);
	blocksLayout->addWidget(blocksHint);
	blocksLayout->addStretch();
	blocks.editor = blocksEditor;

	return { info, search, blocks };
}

void PagedTextDocument::newFile() {
	d->discarded = false;
	if (d->cache) {
		d->cache->removeSession(d->sessionId());
	}
	d->detachSharedBuffer();
	d->path.clear();
	d->fileStampModified = {};
	d->fileStampSize = -1;
	d->dataFromFile = false;
	setVariable(QStringLiteral("path"), QString());
	d->editor->newDocument();
	if (d->dataMode) {
		// Данные контекста — тоже содержимое документа, его нужно очистить.
		setVariable(kDataVariableName, QString());
	}
	setTitle(tr("Без имени"));
	setModified(false);
	d->syncEncodingLabel();
	d->updateFormatButton();
	d->updateHighlightButton();
	d->updateEditButtons();
	d->updateInfoLabels();
	emit propertiesChanged();
	d->scheduleAutosave();
}

void PagedTextDocument::openFile(const QString& path) {
	if (path.isEmpty()) {
		return;
	}

	d->detachSharedBuffer();
	d->discarded = false;
	d->path = path;
	const QFileInfo openedInfo(path);
	d->fileStampModified = openedInfo.lastModified();
	d->fileStampSize = openedInfo.exists() ? openedInfo.size() : -1;
	// Файл, открытый явно, становится источником истины: data не меняется.
	d->dataFromFile = d->dataMode;
	setVariable(QStringLiteral("path"), path);
	setTitle(QFileInfo(path).fileName());
	d->editor->openFile(path, d->editor->encoding().isEmpty()
		? QStringLiteral("UTF-8") : d->editor->encoding());
	d->syncEncodingLabel();
	d->syncHighlightingCombo();
	d->updateFormatButton();
	d->updateEditButtons();
	if (d->cache) {
		d->cache->recordRecentFile(path, QFileInfo(path).fileName());
	}
	emit propertiesChanged();
	d->scheduleAutosave();
}

bool PagedTextDocument::maybeClose() {
	// Закрытие приложения не должно превращаться в диалог для каждого
	// редактора: сессия сохраняется, а восстановление выполнится при старте.
	if (auto* application = QCoreApplication::instance()) {
		if (application->property("redcomplex.applicationClosing").toBool()) {
			// Открытые на момент завершения вкладки, включая чистые,
			// восстанавливаются; вручную закрытые сюда уже не попадают.
			d->saveSessionNow(true);
			return true;
		}
	}

	const auto markClosed = [this] {
		d->closed = true;
		if (d->autosaveTimer) {
			d->autosaveTimer->stop();
		}
	};

	if (!isModified()) {
		// Сохранённый документ нечего восстанавливать.
		markClosed();
		if (d->cache) {
			d->cache->removeSession(d->sessionId());
		}
		return true;
	}

	const auto answer = QMessageBox::question(this,
		tr("Несохранённые изменения"),
		tr("Сохранить изменения в «%1»?").arg(title()),
		QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
		QMessageBox::Save);
	if (answer == QMessageBox::Cancel) {
		return false;
	}
	if (answer == QMessageBox::Save) {
		const bool saved = save();
		if (saved) {
			markClosed();
		}
		return saved;
	}

	// Правки отброшены осознанно: сессия не должна восстановиться.
	markClosed();
	d->discarded = true;
	if (d->cache) {
		d->cache->removeSession(d->sessionId());
	}
	return true;
}

bool PagedTextDocument::save() {
	// Редактор блока не пишет отдельный файл: его текст уходит в буфер
	// основного документа.
	if (!d->blockParentSession.isEmpty()) {
		return d->saveLinkedBlock();
	}

	// Документ на общем буфере без пути: содержимое уже в буфере, отдельного
	// файла нет — сохранение фиксирует это состояние.
	if (d->sharedBuffer && d->path.isEmpty()) {
		if (!d->editor->hasBufferWriteAccess()) {
			if (d->statusLabel) {
				d->statusLabel->setText(tr(
					"Общий буфер занят другим писателем: сохранение недоступно"));
			}
			return false;
		}

		if (d->statusLabel) {
			d->statusLabel->setText(tr("Сохранено в буфер: %1")
				.arg(d->sharedBufferName));
		}
		// Содержимое уже в буфере; фиксируем точку сохранения, чтобы вкладка
		// перестала показывать несохранённые изменения.
		d->editor->markContentSaved();
		if (auto context = this->context()) {
			context->fireEvent(CommandContext::documentSaveCompleteEvent());
		}
		return true;
	}

	// Режим данных без файла: текст возвращается в переменную контекста,
	// диалог выбора файла не нужен.
	if (d->dataMode && d->path.isEmpty()) {
		return d->persistData();
	}

	QString path = d->path;
	if (path.isEmpty()) {
		path = QFileDialog::getSaveFileName(this, tr("Сохранить файл"),
			QDir::current().filePath(title() + QStringLiteral(".txt")),
			tr("Все файлы (*.*)"));
		if (path.isEmpty()) {
			return false;
		}
	}

	// Для общего буфера запись идёт через буфер, после чего документ
	// отключается от контекста и продолжает работать с файлом.
	const bool saved = d->saveToPath(path);
	if (saved && d->dataMode && !d->dataFromFile) {
		// Файла не было: текст остаётся доступен и как данные контекста.
		setVariable(QStringLiteral("data"), d->editor->text());
	}

	return saved;
}

bool PagedTextDocument::openBuffer(const QString& name) {
	const QString bufferName = name.trimmed();
	if (!context() || bufferName.isEmpty()) {
		return false;
	}

	const auto buffer = context()->buffer(bufferName);
	if (!buffer) {
		return false;
	}

	if (d->sharedBuffer == buffer) {
		return true;
	}

	d->detachSharedBuffer();
	d->attachSharedBuffer(buffer, bufferName);
	return d->sharedBuffer != nullptr;
}

bool PagedTextDocument::saveToBuffer(const QString& name, QString* error) {
	if (error) {
		error->clear();
	}

	const QString bufferName = name.trimmed();
	if (!context() || bufferName.isEmpty()) {
		if (error) {
			*error = tr("Не задано имя буфера");
		}
		return false;
	}

	auto target = context()->buffer(bufferName);
	if (!target) {
		target = std::make_shared<ContextBuffer>();
		if (d->sharedBuffer) {
			target->setMimeTypes(d->sharedBuffer->mimeTypes());
		}

		if (!context()->setBuffer(bufferName, target)) {
			if (error) {
				*error = tr("Контекст запрещает создать буфер: %1")
					.arg(bufferName);
			}
			return false;
		}
	}

	if (!d->editor->copyToBuffer(*target)) {
		if (error) {
			*error = tr("Буфер занят другим писателем: %1").arg(bufferName);
		}
		return false;
	}

	return true;
}

void PagedTextDocument::refresh() {
	// Общий буфер обновляется сам по уведомлениям его владельца: перечитывать
	// файл здесь нельзя, иначе редактор потеряет связь с буфером.
	if (d->sharedBuffer) {
		d->updateInfoLabels();
		return;
	}

	if (d->path.isEmpty() || d->editor->isIndexing()) {
		return;
	}

	// Перечитывание файла потеряло бы несохранённые правки.
	if (d->editor->isModified()) {
		if (d->statusLabel) {
			d->statusLabel->setText(tr("Есть несохранённые изменения"));
		}
		return;
	}

	d->editor->openFile(d->path, d->editor->encoding());
}

void PagedTextDocument::onContextAttached() {
	d->attachingContext = true;

	// Стандартное имя `location` — алиас собственного `path`: документ
	// находится по стандартному имени, значение при этом одно.
	if (const auto ctx = context()) {
		ctx->setVariableAlias(QStringLiteral("location"), QStringLiteral("path"));
	}

	// Фоновые задачи редактора (индексация, поиск, форматирование)
	// регистрируются в реестре контроллера: документ берёт его из своего
	// контекста, как и остальные общие инстансы (WidgetRegistry, сервисы).
	if (auto* controller = context() ? context()->commandController() : nullptr) {
		d->editor->setBackgroundTaskRegistry(controller->backgroundTasks());
	}

	// Глобальные параметры текста — значения по умолчанию для нового
	// документа: шрифт, перенос строк, кодировка и предел буфера.
	d->applyTextDefaults();
	d->applyRequestedLanguage();
	d->applyRequestedEditorFormat();

	// Отступы режима чтения и цвета блоков — оформление из темы профиля.
	d->loadReadingTheme();
	d->loadFoldTheme();

	// Кеш в базе: состояние несохранённых документов переживает перезапуск.
	d->setupCache();
	// Идентификатор сессии — часть состояния документа: общий механизм
	// восстановления сохраняет его и передаёт при повторном создании.
	if (const auto session = d->sessionId(); !session.isEmpty()) {
		setVariable(QStringLiteral("text.session"), session);
	}
	d->attachingContext = false;
	d->syncEditorContextVariables();
	d->setupBlockLink();
	if (d->cache) {
		d->cachedSession = d->cache->loadSession(d->sessionId());
		if (d->cachedSession) {
			const QString currentPath = hasVariable(QStringLiteral("path"))
				? variable(QStringLiteral("path")).toString() : QString();
			if (!d->cachedSession->path.isEmpty()) {
				if (!currentPath.isEmpty()
					&& currentPath != d->cachedSession->path) {
					// Тот же id открыт с другим файлом: старая сессия не
					// относится к этому документу.
					d->cache->removeSession(d->sessionId());
					d->cachedSession.reset();
				}
				else if (currentPath.isEmpty()) {
					setVariable(QStringLiteral("path"),
						d->cachedSession->path);
				}
			}
		}
	}

	if (d->bufferConnection) {
		QObject::disconnect(d->bufferConnection);
		d->bufferConnection = { };
	}

	// Буфер `data` мог появиться в контексте позже создания документа.
	if (const auto ctx = context()) {
		d->bufferConnection = QObject::connect(ctx.get(),
			&CommandContext::bufferChanged, this,
			[this](const QString&, const QString& name) {
				if (!context()) {
					return;
				}

				// Замену или удаление уже подключённого буфера отслеживаем
				// по его имени, даже если это не `data`.
				if (d->sharedBuffer && name == d->sharedBufferName) {
					const auto current = context()->buffer(name);
					if (!current) {
						d->detachSharedBuffer();
						return;
					}
					if (current != d->sharedBuffer) {
						d->attachSharedBuffer(current, name);
					}
					return;
				}

				if (name != kDataBufferName) {
					return;
				}

				const auto buffer = context()->buffer(kDataBufferName);
				if (!buffer) {
					// Буфер убрали из контекста: документ возвращается к
					// собственному пустому буферу.
					d->detachSharedBuffer();
					return;
				}

				if (d->sharedBuffer == buffer) {
					return;
				}

				// Буфер появился позже или был заменён другой сущностью.
				d->attachSharedBuffer(buffer, kDataBufferName);
			});
	}

	// Если в контексте есть общий буфер `data`, документ работает с ним,
	// а не с файлом: редактор получает только интерфейс буфера.
	if (const auto buffer = context() ? context()->buffer(kDataBufferName) : nullptr) {
		d->attachSharedBuffer(buffer, kDataBufferName);
		return;
	}

	const auto path = variable(QStringLiteral("path"), QString()).toString();

	// Переменная `data` — текст без файла (свойства-команды SystemRouter,
	// команда `documents ... data=`): документ показывает его, а сохранение
	// возвращает обратно в контекст.
	if (hasVariable(kDataVariableName)) {
		d->dataMode = true;
		const auto data = variable(kDataVariableName).toString();
		const QFileInfo info(path);
		if (!path.isEmpty() && info.exists() && info.isFile()) {
			// Источник истины — файл: data не изменяем.
			d->dataFromFile = true;
			openFile(path);
			return;
		}

		if (!path.isEmpty()) {
			// Файла ещё нет: данные берём из data, путь нужен для сохранения.
			d->path = path;
			d->applyDataText(data);
			setTitle(info.fileName());
			d->syncEncodingLabel();
			d->syncHighlightingCombo();
			d->updateFormatButton();
			if (d->cachedSession && d->cachedSession->path.isEmpty()) {
				d->restoreCacheState(*d->cachedSession);
			}
			return;
		}

		d->applyDataText(data);
		if (d->cachedSession && d->cachedSession->path.isEmpty()) {
			d->restoreCacheState(*d->cachedSession);
		}
		return;
	}

	if (path.isEmpty()) {
		if (d->cachedSession && d->cachedSession->path.isEmpty()) {
			d->restoreCacheState(*d->cachedSession);
		}
		return;
	}

	openFile(path);
}

void PagedTextDocument::onGlobalTextFontChanged(int fontSize, const QString& fontFamily,
	bool initial) {
	DocumentWidget::onGlobalTextFontChanged(fontSize, fontFamily, initial);
	applyTextFontToEditor(d->editor, fontSize, fontFamily, initial);
}

void PagedTextDocument::onContextVariableChanged(const QString& name, const QVariant& value) {
	// Появление или изменение `data`: документ показывает текст из контекста.
	// Так свойство-команда SystemRouter передаёт скрипт уже открытому
	// редактору; существующий файл остаётся источником истины.
	if (name == kDataVariableName && !d->sharedBuffer) {
		const bool fileExists = !d->path.isEmpty() && QFileInfo::exists(d->path);
		if (fileExists || isModified()) {
			return;
		}

		const auto data = value.toString();
		if (d->dataMode && d->editor->text() == data) {
			return;
		}

		d->dataMode = true;
		d->dataFromFile = false;
		d->applyDataText(data);
		return;
	}

	if (name != QLatin1String("path")) {
		return;
	}

	if (d->sharedBuffer) {
		const auto newPath = value.toString();
		// Путь, совпадающий с текущим, — это сохранение общего буфера.
		if (newPath.isEmpty() || newPath == d->path) {
			return;
		}
		d->detachSharedBuffer();
	}

	const auto path = value.toString();
	if (path == d->path) {
		return;
	}

	if (path.isEmpty()) {
		newFile();
		return;
	}

	openFile(path);
}

QList<DocumentVariable> PagedTextDocumentMetadata::variables() const {
	return {
		{ QStringLiteral("path"), { QString::fromLatin1(DocumentVariableMime::kFilePath) } },
		// `location` — второе имя пути: документ находится по обоим именам.
		{ QStringLiteral("location"),
			{ QString::fromLatin1(DocumentVariableMime::kFilePath) } }
	};
}

QStringList PagedTextDocumentMetadata::restoreVariables() const {
	// Файл восстанавливается по пути, виртуальный документ — по содержимому.
	// `text.session` — идентификатор кеша: без него после перезапуска новый
	// контекст не нашёл бы несохранённое состояние редактора.
	return { QStringLiteral("path"), QStringLiteral("data"),
		QStringLiteral("text.session") };
}

