#include "Content/TextEditorModule/documents/paged_text_document.h"
#include "Content/TextEditorModule/documents/text_document_options.h"
#include "Libs/BaseWidgets/editor/formatters/formatter_plugin_manager.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"
#include "Libs/BaseWidgets/editor/languages/language_info.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/editor/navigation/text_navigation.h"
#include "Libs/BaseWidgets/editor/widgets/editor_encodings.h"
#include "Libs/BaseWidgets/editor/widgets/editor_settings_builder.h"
#include "Libs/BaseWidgets/editor/widgets/encoding_dialog.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"
#include "Libs/BaseWidgets/editor/widgets/search_bar.h"
#include "Libs/BaseWidgets/ribbon/document_ribbon.h"
#include "Libs/BaseWidgets/ribbon/ribbon_button.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/command_context/context_buffer.h"
#include "Libs/Engine/scripting/command_controller.h"
#include "Libs/Engine/ui/main_window.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QCompleter>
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
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>

namespace {
/// Имя буфера контекста, к которому подключается документ.
const QString kDataBufferName = QStringLiteral("data");
/// Имя переменной контекста с текстом документа без файла.
const QString kDataVariableName = QStringLiteral("data");
} // namespace

struct PagedTextDocument::Private {
	PagedTextDocument* q = nullptr;
	PagedTextEditor* editor = nullptr;
	DocumentRibbon* ribbon = nullptr;
	RibbonButton* searchButton = nullptr;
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

	QLabel* linesLabel = nullptr;
	QLabel* statusLabel = nullptr;
	QLabel* cursorLabel = nullptr;
	QLabel* encodingLabel = nullptr;
	QLabel* maxLineLabel = nullptr;
	QLabel* sizeLabel = nullptr;
	QLabel* dirtyPagesLabel = nullptr;
	QLabel* bufferLabel = nullptr;
	QLabel* spilledLabel = nullptr;
	QCheckBox* caseSensitiveCheck = nullptr;
	QCheckBox* lineNumbersCheck = nullptr;
	QCheckBox* cursorLineHighlightCheck = nullptr;
	QComboBox* fontSizeCombo = nullptr;
	QComboBox* wordWrapCombo = nullptr;
	QComboBox* highlightingCombo = nullptr;

	QString path;

	/// Режим данных: содержимое берётся из переменной контекста `data` и
	/// возвращается в неё при сохранении, файл при этом не обязателен. Так
	/// работают свойства-команды SystemRouter и команда `documents ... data=`.
	bool dataMode = false;
	/// `data` пришла вместе с существующим файлом: источник истины — файл.
	bool dataFromFile = false;

	/// Общий буфер из контекста (`data`); nullptr — обычный файл/без имени.
	std::shared_ptr<ContextBuffer> sharedBuffer;
	QString sharedBufferName;
	QMetaObject::Connection bufferConnection;
	QLabel* bufferModeLabel = nullptr;
	QMenu* openMenu = nullptr;
	QMenu* saveMenu = nullptr;

	/// Реестр стратегий Ctrl+Left/Right: хранит экземпляр стратегии, пока
	/// жив документ, — редактор держит только указатель.
	TextNavigationStrategyRegistry navigationStrategies;

	void createRibbon();
	QWidget* createSearchBar();
	void setSearchVisible(bool visible);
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
	void formatDocument();
	void saveDocument();
	/// Спросить подтверждение, если правки будут потеряны.
	bool confirmDiscard();
	/// Применить глобальные параметры текстовых документов как значения
	/// по умолчанию (шрифт, перенос строк, кодировка, предел буфера).
	void applyTextDefaults();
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

	auto* searchGroup = ribbon->addGroup(PagedTextDocument::tr("Поиск"));
	searchButton = ribbon->addButton(searchGroup, QStringLiteral("🔍"),
		PagedTextDocument::tr("Поиск (показать/скрыть)"), QStringLiteral("search"));
	searchButton->setCheckable(true);
	connect(searchButton, &RibbonButton::toggled, q, [this](bool checked) {
		setSearchVisible(checked);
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
		auto* controller = context ? context->commandController() : nullptr;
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
		detachSharedBuffer();
		path = targetPath;
		q->setVariable(QStringLiteral("path"), targetPath);
		q->setTitle(QFileInfo(targetPath).fileName());
		editor->openFile(targetPath, encoding);
		q->setModified(false);
	}
	else {
		path = targetPath;
		q->setVariable(QStringLiteral("path"), targetPath);
		q->setTitle(QFileInfo(targetPath).fileName());
		q->setModified(false);
	}

	syncEncodingLabel();
	updateEditButtons();
	updateInfoLabels();
	emit q->propertiesChanged();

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
	return answer == QMessageBox::Yes;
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
	encodingLabel->setText(title);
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
	if (wordWrapCombo) {
		const QSignalBlocker blocker(wordWrapCombo);
		wordWrapCombo->setCurrentIndex(wordWrapCombo->findData(enabled ? 1 : 0));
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
		});
	connect(d->editor, &PagedTextEditor::cursorPositionChanged, this,
		[this](int line, int column) {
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
	});
	connect(d->editor, &PagedTextEditor::wordWrapChanged, this, [this](bool enabled) {
		d->syncWordWrap(enabled);
	});
	connect(d->editor, &PagedTextEditor::lineNumbersVisibleChanged, this,
		[this](bool visible) {
			if (d->lineNumbersCheck) {
				const QSignalBlocker blocker(d->lineNumbersCheck);
				d->lineNumbersCheck->setChecked(visible);
			}
		});
	connect(d->editor, &PagedTextEditor::cursorLineHighlightEnabledChanged, this,
		[this](bool enabled) {
			if (d->cursorLineHighlightCheck) {
				const QSignalBlocker blocker(d->cursorLineHighlightCheck);
				d->cursorLineHighlightCheck->setChecked(enabled);
			}
		});
	connect(d->editor, &PagedTextEditor::highlightingChanged, this, [this] {
		d->syncHighlightingCombo();
		d->updateFormatButton();
		d->updateHighlightButton();
	});
	connect(d->editor, &PagedTextEditor::highlightingEnabledChanged, this,
		[this](bool) {
			d->updateHighlightButton();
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

PagedTextDocument::~PagedTextDocument() = default;

PagedTextEditor* PagedTextDocument::editor() const {
	return d->editor;
}

QWidget* PagedTextDocument::createPropertiesEditor(QWidget* parent) {
	auto* widget = new QWidget(parent);
	auto* form = new QFormLayout(widget);

	auto* pathLabel = new QLabel(
		d->path.isEmpty() ? tr("<не задан>") : QDir::toNativeSeparators(d->path), widget);
	pathLabel->setWordWrap(true);
	pathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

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

	form->addRow(tr("Файл:"), pathLabel);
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
	d->wordWrapCombo = settings.addLineWrapRow(form,
		d->editor->wordWrap() ? 1 : 0, /*allowAuto*/ false,
		[this](int value) {
			d->editor->setWordWrap(value == 1);
		});
	d->lineNumbersCheck = settings.addLineNumbersRow(form,
		QStringLiteral("PagedLineNumbers"), d->editor->lineNumbersVisible(),
		[this](bool checked) {
			d->editor->setLineNumbersVisible(checked);
		});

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
	return { info, search };
}

void PagedTextDocument::newFile() {
	d->detachSharedBuffer();
	d->path.clear();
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
}

void PagedTextDocument::openFile(const QString& path) {
	if (path.isEmpty()) {
		return;
	}

	d->detachSharedBuffer();
	d->path = path;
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
	emit propertiesChanged();
}

bool PagedTextDocument::save() {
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
			return;
		}

		d->applyDataText(data);
		return;
	}

	if (path.isEmpty()) {
		return;
	}

	openFile(path);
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
	return { QStringLiteral("path"), QStringLiteral("data") };
}

