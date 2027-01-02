#include "Content/DatabaseModule/documents/database_query_document.h"
#include "Content/DatabaseModule/models/database_info.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Content/DatabaseModule/widgets/database_query_widget.h"
#include "Libs/BaseWidgets/editor/formatters/formatter_plugin_manager.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"
#include "Libs/BaseWidgets/editor/widgets/replace_dialog.h"
#include "Libs/BaseWidgets/editor/widgets/search_bar.h"
#include "Libs/BaseWidgets/ribbon/document_ribbon.h"
#include "Libs/BaseWidgets/ribbon/ribbon_button.h"
#include "Libs/DocumentsUI/documents_ui_controller.h"
#include "Libs/DocumentsUI/ui/main_window.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_buffer.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QShortcut>
#include <QTableWidget>
#include <QToolButton>
#include <QVariantMap>
#include <QVBoxLayout>
#include <QWidget>

namespace {
const QString kQueryVariable = QStringLiteral("query");
const QString kDatabaseVariable = QStringLiteral("database");

QString openDatabaseLabel(const OpenDatabaseInfo& info) {
	if (!info.name.isEmpty()) {
		return info.name;
	}
	const QString fileName = QFileInfo(info.path).fileName();
	return fileName.isEmpty() ? info.type : fileName;
}
} // namespace

struct DatabaseQueryDocument::Private {
	DatabaseQueryDocument* q = nullptr;
	DatabasesService* databases = nullptr;
	DatabaseQueryWidget* widget = nullptr;
	PagedTextEditor* editor = nullptr;
	DocumentRibbon* ribbon = nullptr;
	QComboBox* databaseCombo = nullptr;

	RibbonButton* executeButton = nullptr;
	RibbonButton* openButton = nullptr;
	RibbonButton* saveButton = nullptr;
	RibbonButton* undoButton = nullptr;
	RibbonButton* redoButton = nullptr;
	RibbonButton* cutButton = nullptr;
	RibbonButton* copyButton = nullptr;
	RibbonButton* pasteButton = nullptr;
	RibbonButton* requestWriteAccessButton = nullptr;
	RibbonButton* releaseWriteAccessButton = nullptr;
	RibbonButton* formatButton = nullptr;
	RibbonButton* highlightButton = nullptr;
	RibbonButton* searchButton = nullptr;
	RibbonButton* replaceButton = nullptr;

	QMenu* openMenu = nullptr;
	QMenu* saveMenu = nullptr;
	SearchBar* search = nullptr;
	QWidget* searchBar = nullptr;
	ReplaceDialog* replaceDialog = nullptr;
	QPointer<QCheckBox> caseSensitiveCheck;

	QString path;
	/// Общий буфер контекста, если редактор подключён к нему кнопкой
	/// «Открыть буфер»; nullptr — собственный текст документа.
	std::shared_ptr<ContextBuffer> sharedBuffer;
	QString sharedBufferName;

	/// Идёт применение состояния из контекста или запись в контекст:
	/// обратная реакция редактора/комбо в это время не нужна.
	bool applying = false;

	void createRibbon();
	QWidget* createSearchBar();
	void setSearchVisible(bool visible);
	void showReplaceDialog();

	void refreshOpenMenu();
	void chooseOpenFile();
	void chooseSaveAs();
	void chooseSaveToBuffer();
	void saveDocument();
	void newFile();
	void openFile(const QString& targetPath);
	bool saveToPath(const QString& targetPath);
	bool confirmDiscard();
	void openBuffer(const QString& name);
	bool saveToBuffer(const QString& name, QString* error);
	void detachSharedBuffer();
	void onEditorContentChanged();

	void updateEditButtons();
	void updateBufferAccess();
	void updateFormatButton();
	void updateHighlightButton();
	void formatDocument();
	/// Открыть выделение таблицы в новом документе, умеющем править буфер
	/// (`buffer-editor`): это стандартный диалог создания документа.
	void openInEditor(const QString& text);

	void refreshDatabaseCombo();
	void selectDatabaseByValue(const QString& value, bool openIfKnown);
};

void DatabaseQueryDocument::Private::createRibbon() {
	ribbon = new DocumentRibbon(q);

	// Набор кнопок повторяет ленту PagedTextDocument, но управляет верхним
	// PagedTextEditor этого документа. TextEditorModule уже зависит от
	// DatabaseModule, поэтому переиспользовать его класс документа нельзя:
	// подписи, глифы, подсказки и objectName кнопок держим теми же.
	auto* fileGroup = ribbon->addGroup(DatabaseQueryDocument::tr("Файл"));
	connect(ribbon->addButton(fileGroup, QStringLiteral("🗋"),
		DatabaseQueryDocument::tr("Новый файл")), &RibbonButton::clicked, q,
		[this] {
			if (confirmDiscard()) {
				newFile();
			}
		});
	openButton = ribbon->addButton(fileGroup, QStringLiteral("📂"),
		DatabaseQueryDocument::tr("Открыть файл или буфер контекста"));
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
	connect(ribbon->addButton(fileGroup, QStringLiteral("⟳"),
		DatabaseQueryDocument::tr("Перечитать файл")), &RibbonButton::clicked, q,
		[this] {
			if (!path.isEmpty() && confirmDiscard()) {
				openFile(path);
			}
		});
	saveButton = ribbon->addButton(fileGroup, QStringLiteral("💾"),
		DatabaseQueryDocument::tr("Сохранить"));
	saveButton->setObjectName(QStringLiteral("PagedSaveButton"));
	connect(saveButton, &RibbonButton::clicked, q, [this] {
		saveDocument();
	});
	saveMenu = new QMenu(saveButton);
	saveMenu->setObjectName(QStringLiteral("PagedSaveMenu"));
	auto* saveAsAction = saveMenu->addAction(
		DatabaseQueryDocument::tr("Сохранить как…"));
	saveAsAction->setObjectName(QStringLiteral("PagedSaveAsAction"));
	connect(saveAsAction, &QAction::triggered, q, [this] {
		chooseSaveAs();
	});
	auto* saveToBufferAction = saveMenu->addAction(
		DatabaseQueryDocument::tr("Сохранить в другой буфер…"));
	saveToBufferAction->setObjectName(QStringLiteral("PagedSaveToBufferAction"));
	connect(saveToBufferAction, &QAction::triggered, q, [this] {
		chooseSaveToBuffer();
	});
	saveButton->mainButton()->setMenu(saveMenu);
	saveButton->mainButton()->setPopupMode(QToolButton::MenuButtonPopup);

	auto* editGroup = ribbon->addGroup(DatabaseQueryDocument::tr("Правка"));
	undoButton = ribbon->addButton(editGroup, QStringLiteral("↶"),
		DatabaseQueryDocument::tr("Отменить правку"));
	undoButton->setObjectName(QStringLiteral("PagedUndoButton"));
	connect(undoButton, &RibbonButton::clicked, q, [this] {
		editor->undo();
	});
	redoButton = ribbon->addButton(editGroup, QStringLiteral("↷"),
		DatabaseQueryDocument::tr("Повторить отменённую правку"));
	redoButton->setObjectName(QStringLiteral("PagedRedoButton"));
	connect(redoButton, &RibbonButton::clicked, q, [this] {
		editor->redo();
	});
	cutButton = ribbon->addButton(editGroup, QStringLiteral("✂️"),
		DatabaseQueryDocument::tr("Вырезать выделенное в буфер обмена"));
	cutButton->setObjectName(QStringLiteral("PagedCutButton"));
	connect(cutButton, &RibbonButton::clicked, q, [this] {
		editor->cut();
	});
	copyButton = ribbon->addButton(editGroup, QStringLiteral("⧉"),
		DatabaseQueryDocument::tr("Копировать выделенное в буфер обмена"));
	copyButton->setObjectName(QStringLiteral("PagedCopyButton"));
	connect(copyButton, &RibbonButton::clicked, q, [this] {
		editor->copy();
	});
	pasteButton = ribbon->addButton(editGroup, QStringLiteral("📋"),
		DatabaseQueryDocument::tr("Вставить из буфера обмена"));
	pasteButton->setObjectName(QStringLiteral("PagedPasteButton"));
	connect(pasteButton, &RibbonButton::clicked, q, [this] {
		editor->paste();
	});

	requestWriteAccessButton = ribbon->addButton(editGroup, QStringLiteral("🔓"),
		DatabaseQueryDocument::tr(
			"Получить доступ на запись к общему буферу"));
	requestWriteAccessButton->setObjectName(
		QStringLiteral("PagedRequestWriteAccessButton"));
	connect(requestWriteAccessButton, &RibbonButton::clicked, q, [this] {
		editor->requestBufferWriteAccess();
		updateBufferAccess();
	});

	releaseWriteAccessButton = ribbon->addButton(editGroup, QStringLiteral("🔒"),
		DatabaseQueryDocument::tr(
			"Вернуть буфер: отдать эксклюзивный доступ"));
	releaseWriteAccessButton->setObjectName(
		QStringLiteral("PagedReleaseWriteAccessButton"));
	connect(releaseWriteAccessButton, &RibbonButton::clicked, q, [this] {
		editor->releaseBufferWriteAccess();
		updateBufferAccess();
	});

	formatButton = ribbon->addButton(editGroup, QStringLiteral("✨"),
		DatabaseQueryDocument::tr(
			"Форматировать документ (несохранённый — только в памяти)"));
	formatButton->setObjectName(QStringLiteral("PagedFormatButton"));
	connect(formatButton, &RibbonButton::clicked, q, [this] {
		formatDocument();
	});

	highlightButton = ribbon->addButton(editGroup, QStringLiteral("🎨"),
		DatabaseQueryDocument::tr(
			"Подсветка текста (включить/выключить)"));
	highlightButton->setObjectName(QStringLiteral("PagedHighlightButton"));
	highlightButton->setCheckable(true);
	highlightButton->setChecked(editor->isHighlightingEnabled());
	connect(highlightButton, &RibbonButton::toggled, q, [this](bool checked) {
		editor->setHighlightingEnabled(checked);
	});

	auto* blocksGroup = ribbon->addGroup(DatabaseQueryDocument::tr("Блоки"));
	auto* unfoldAllButton = ribbon->addButton(blocksGroup, QStringLiteral("⊞"),
		DatabaseQueryDocument::tr("Развернуть все блоки"));
	unfoldAllButton->setObjectName(QStringLiteral("PagedUnfoldAllButton"));
	connect(unfoldAllButton, &RibbonButton::clicked, q, [this] {
		editor->unfoldAll();
	});

	auto* searchGroup = ribbon->addGroup(DatabaseQueryDocument::tr("Поиск"));
	searchButton = ribbon->addButton(searchGroup, QStringLiteral("🔍"),
		DatabaseQueryDocument::tr("Поиск (показать/скрыть)"),
		QStringLiteral("search"));
	searchButton->setCheckable(true);
	connect(searchButton, &RibbonButton::toggled, q, [this](bool checked) {
		setSearchVisible(checked);
	});
	replaceButton = ribbon->addButton(searchGroup, QStringLiteral("⇋"),
		DatabaseQueryDocument::tr("Замена — найти и заменить в диалоге"));
	replaceButton->setObjectName(QStringLiteral("PagedReplaceButton"));
	connect(replaceButton, &RibbonButton::clicked, q, [this] {
		showReplaceDialog();
	});

	// Группа запроса идёт после всех групп редактора.
	auto* queryGroup = ribbon->addGroup(DatabaseQueryDocument::tr("Запрос"));
	databaseCombo = new QComboBox(queryGroup->parentWidget());
	databaseCombo->setObjectName(QStringLiteral("DatabaseQueryCombo"));
	databaseCombo->setToolTip(DatabaseQueryDocument::tr(
		"Открытые в данный момент базы данных"));
	databaseCombo->setPlaceholderText(DatabaseQueryDocument::tr(
		"Нет открытых баз"));
	databaseCombo->setSizeAdjustPolicy(
		QComboBox::AdjustToMinimumContentsLengthWithIcon);
	databaseCombo->setMinimumContentsLength(12);
	databaseCombo->setMaxVisibleItems(20);
	databaseCombo->setEnabled(false);
	queryGroup->addWidget(databaseCombo);
	executeButton = ribbon->addButton(queryGroup, QStringLiteral("▶"),
		DatabaseQueryDocument::tr("Выполнить выделенный запрос или весь текст (F5 или Alt+X)"));
	executeButton->setObjectName(QStringLiteral("DatabaseQueryExecuteButton"));
	connect(executeButton, &RibbonButton::clicked, q, [this] {
		q->executeQuery();
	});

	connect(ribbon, &DocumentRibbon::propertiesRequested, q,
		[this](const QString& groupId) {
			q->showProperties(groupId);
		});
}

QWidget* DatabaseQueryDocument::Private::createSearchBar() {
	search = new SearchBar(q);
	search->hide();

	connect(search, &SearchBar::queryChanged, q, [this](const QString& text) {
		editor->setSearchQuery(text);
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
	connect(search, &SearchBar::settingsRequested, q, [this] {
		q->showProperties(QStringLiteral("search"));
	});

	return search;
}

void DatabaseQueryDocument::Private::setSearchVisible(bool visible) {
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

void DatabaseQueryDocument::Private::showReplaceDialog() {
	if (!replaceDialog) {
		replaceDialog = new ReplaceDialog(editor, q);
		replaceDialog->setSearchHandler([this](const QString& query) {
			if (search) {
				const QSignalBlocker blocker(search->input());
				search->input()->setText(query);
			}
			editor->setSearchQuery(query);
		});
	}

	const QString active = search && searchBar && !searchBar->isHidden()
		? search->input()->text() : editor->searchQuery();
	if (!active.isEmpty()) {
		replaceDialog->setQuery(active);
	}

	replaceDialog->show();
	replaceDialog->raise();
	replaceDialog->activateWindow();
}

void DatabaseQueryDocument::Private::refreshOpenMenu() {
	if (!openMenu) {
		return;
	}

	openMenu->clear();
	auto* fileAction = openMenu->addAction(
		DatabaseQueryDocument::tr("Открыть файл…"));
	fileAction->setObjectName(QStringLiteral("PagedOpenFileAction"));
	connect(fileAction, &QAction::triggered, q, [this] {
		chooseOpenFile();
	});

	auto* bufferMenu = openMenu->addMenu(
		DatabaseQueryDocument::tr("Открыть буфер"));
	bufferMenu->setObjectName(QStringLiteral("PagedOpenBufferMenu"));
	const QStringList names = q->context()
		? q->context()->bufferNames() : QStringList();
	if (names.isEmpty()) {
		auto* empty = bufferMenu->addAction(
			DatabaseQueryDocument::tr("Буферов нет"));
		empty->setEnabled(false);
		return;
	}

	for (const QString& name : names) {
		auto* action = bufferMenu->addAction(name);
		action->setObjectName(QStringLiteral("PagedOpenBufferAction"));
		connect(action, &QAction::triggered, q, [this, name] {
			if (confirmDiscard()) {
				openBuffer(name);
			}
		});
	}
}

void DatabaseQueryDocument::Private::chooseOpenFile() {
	const auto selected = QFileDialog::getOpenFileName(q,
		DatabaseQueryDocument::tr("Открыть файл"), QDir::currentPath(),
		DatabaseQueryDocument::tr("SQL-файлы (*.sql);;Все файлы (*.*)"));
	if (!selected.isEmpty() && confirmDiscard()) {
		openFile(selected);
	}
}

void DatabaseQueryDocument::Private::chooseSaveAs() {
	const QString suggested = path.isEmpty()
		? QDir::current().filePath(QStringLiteral("query.sql")) : path;
	const QString selected = QFileDialog::getSaveFileName(q,
		DatabaseQueryDocument::tr("Сохранить как"), suggested,
		DatabaseQueryDocument::tr("SQL-файлы (*.sql);;Все файлы (*.*)"));
	if (selected.isEmpty()) {
		return;
	}

	if (!saveToPath(selected)) {
		QMessageBox::warning(q, DatabaseQueryDocument::tr("Сохранение файла"),
			DatabaseQueryDocument::tr("Не удалось сохранить файл"));
	}
}

void DatabaseQueryDocument::Private::chooseSaveToBuffer() {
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
		DatabaseQueryDocument::tr("Сохранить в другой буфер"),
		DatabaseQueryDocument::tr("Имя буфера:"), names, current,
		/*editable*/ true, &accepted).trimmed();
	if (!accepted || name.isEmpty()) {
		return;
	}

	QString error;
	if (!saveToBuffer(name, &error)) {
		QMessageBox::warning(q, DatabaseQueryDocument::tr("Сохранить в буфер"),
			error);
	}
}

void DatabaseQueryDocument::Private::saveDocument() {
	q->save();
}

bool DatabaseQueryDocument::Private::confirmDiscard() {
	if (!editor->isModified()) {
		return true;
	}

	const auto answer = QMessageBox::question(q,
		DatabaseQueryDocument::tr("Несохранённые изменения"),
		DatabaseQueryDocument::tr("В запросе есть несохранённые изменения. "
			"Они будут потеряны. Продолжить?"),
		QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
	return answer == QMessageBox::Yes;
}

void DatabaseQueryDocument::Private::newFile() {
	if (sharedBuffer && editor->hasAttachedBuffer()) {
		editor->detachBuffer();
	}
	sharedBuffer.reset();
	sharedBufferName.clear();
	path.clear();
	editor->newDocument();
	q->setModified(editor->isModified());
	updateEditButtons();
	emit q->propertiesChanged();
}

void DatabaseQueryDocument::Private::openFile(const QString& targetPath) {
	if (targetPath.isEmpty()) {
		return;
	}

	detachSharedBuffer();
	path = targetPath;
	editor->openFile(targetPath, editor->encoding().isEmpty()
		? QStringLiteral("UTF-8") : editor->encoding());
	q->setModified(editor->isModified());
	updateEditButtons();
	emit q->propertiesChanged();
}

bool DatabaseQueryDocument::Private::saveToPath(const QString& targetPath) {
	if (sharedBuffer && !editor->hasBufferWriteAccess()) {
		return false;
	}

	const bool wasShared = sharedBuffer != nullptr;
	if (!editor->saveAs(targetPath)) {
		return false;
	}

	if (wasShared) {
		detachSharedBuffer();
	}
	path = targetPath;
	q->setModified(editor->isModified());
	updateEditButtons();
	emit q->propertiesChanged();
	return true;
}

void DatabaseQueryDocument::Private::openBuffer(const QString& name) {
	const auto ctx = q->context();
	if (!ctx) {
		return;
	}

	const auto buffer = ctx->buffer(name);
	if (!buffer) {
		return;
	}
	if (sharedBuffer == buffer && editor->hasAttachedBuffer()) {
		return;
	}

	detachSharedBuffer();
	if (!editor->attachBuffer(buffer, /*requestWriteAccess*/ true)) {
		return;
	}
	sharedBuffer = buffer;
	sharedBufferName = name;
	q->setModified(editor->isModified());
	updateEditButtons();
	updateBufferAccess();
	emit q->propertiesChanged();
}

bool DatabaseQueryDocument::Private::saveToBuffer(const QString& name,
	QString* error) {
	if (error) {
		error->clear();
	}

	const QString bufferName = name.trimmed();
	const auto ctx = q->context();
	if (!ctx || bufferName.isEmpty()) {
		if (error) {
			*error = DatabaseQueryDocument::tr("Не задано имя буфера");
		}
		return false;
	}

	auto target = ctx->buffer(bufferName);
	if (!target) {
		target = std::make_shared<ContextBuffer>();
		if (sharedBuffer) {
			target->setMimeTypes(sharedBuffer->mimeTypes());
		}
		if (!ctx->setBuffer(bufferName, target)) {
			if (error) {
				*error = DatabaseQueryDocument::tr(
					"Контекст запрещает создать буфер: %1").arg(bufferName);
			}
			return false;
		}
	}

	if (!editor->copyToBuffer(*target)) {
		if (error) {
			*error = DatabaseQueryDocument::tr(
				"Буфер занят другим писателем: %1").arg(bufferName);
		}
		return false;
	}

	return true;
}

void DatabaseQueryDocument::Private::detachSharedBuffer() {
	if (!sharedBuffer) {
		return;
	}
	if (editor->hasAttachedBuffer()) {
		editor->detachBuffer();
	}
	sharedBuffer.reset();
	sharedBufferName.clear();
	updateEditButtons();
	updateBufferAccess();
}

void DatabaseQueryDocument::Private::onEditorContentChanged() {
	if (applying) {
		return;
	}
	applying = true;
	q->setDocumentVariable(kQueryVariable, editor->text());
	applying = false;
}

void DatabaseQueryDocument::Private::updateFormatButton() {
	if (formatButton) {
		formatButton->setEnabled(!editor->isFormatting());
	}
}

void DatabaseQueryDocument::Private::updateHighlightButton() {
	if (!highlightButton) {
		return;
	}
	const QSignalBlocker blocker(highlightButton);
	highlightButton->setEnabled(editor->highlightingLanguage() != nullptr);
	highlightButton->setChecked(editor->isHighlightingEnabled());
}

void DatabaseQueryDocument::Private::updateEditButtons() {
	const bool readOnly = editor->isReadOnly();
	const bool ready = editor->lineCount() > 0;
	const bool hasSelection = editor->hasSelection();
	const bool attached = sharedBuffer != nullptr;
	const bool writable = editor->hasBufferWriteAccess();

	if (saveButton) {
		saveButton->setEnabled(editor->isModified() && (!attached || writable));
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
		requestWriteAccessButton->setVisible(attached && !writable);
		requestWriteAccessButton->setEnabled(attached && !writable);
	}
	if (releaseWriteAccessButton) {
		releaseWriteAccessButton->setVisible(attached && writable);
		releaseWriteAccessButton->setEnabled(attached && writable);
	}
}

void DatabaseQueryDocument::Private::updateBufferAccess() {
	updateEditButtons();
}

void DatabaseQueryDocument::Private::formatDocument() {
	if (!editor->canFormat()) {
		QMessageBox::warning(q, DatabaseQueryDocument::tr("Форматирование"),
			DatabaseQueryDocument::tr(
				"Для текущего языка форматирование недоступно."));
		return;
	}

	constexpr qint64 kLargeFileBytes = 5 * 1024 * 1024;
	if (editor->fileSize() > kLargeFileBytes) {
		QMessageBox box(q);
		box.setIcon(QMessageBox::Warning);
		box.setWindowTitle(DatabaseQueryDocument::tr("Форматирование"));
		box.setText(DatabaseQueryDocument::tr(
			"Файл имеет размер %1 МБ. Форматирование прочитает его целиком "
			"и может занять заметное время.")
			.arg(QString::number(editor->fileSize() / (1024.0 * 1024.0), 'f', 1)));
		box.setInformativeText(DatabaseQueryDocument::tr("Продолжить?"));
		auto* ok = box.addButton(DatabaseQueryDocument::tr("Ok"),
			QMessageBox::AcceptRole);
		auto* cancel = box.addButton(DatabaseQueryDocument::tr("Отмена"),
			QMessageBox::RejectRole);
		box.setDefaultButton(cancel);
		box.exec();
		if (box.clickedButton() != ok) {
			return;
		}
	}

	editor->formatDocument();
}

void DatabaseQueryDocument::Private::openInEditor(const QString& text) {
	const auto context = q->context();
	auto* ui = DocumentsUiController::from(context);
	auto* window = ui ? ui->mainWindow() : nullptr;
	if (!window) {
		if (auto* controller = context ? context->commandController() : nullptr) {
			controller->printWarning(DatabaseQueryDocument::tr(
				"database-query: оболочка документов недоступна"));
		}
		return;
	}

	// Тег `buffer-editor` отмечает документы, умеющие править текстовый
	// буфер. Выделение передаётся переменной `data`, как при открытии тела
	// запроса FetchApi или содержимого карточки доски.
	QVariantMap variables;
	variables.insert(QStringLiteral("data"), text);
	const std::shared_ptr<CommandContext> creator = context
		? context->globalContext() : nullptr;
	window->createDocumentFromDialog({ QStringLiteral("buffer-editor") },
		nullptr, creator, variables);
}

void DatabaseQueryDocument::Private::refreshDatabaseCombo() {
	if (!databaseCombo) {
		return;
	}

	const QString previous = widget ? widget->selectedDatabaseKey() : QString();
	const QString desired = q->context()
		? q->context()->variable(kDatabaseVariable).toString() : QString();
	const QList<OpenDatabaseInfo> open = databases
		? databases->openDatabases() : QList<OpenDatabaseInfo>();

	const QSignalBlocker blocker(databaseCombo);
	databaseCombo->clear();
	int preferred = -1;
	int previousIndex = -1;
	for (int i = 0; i < open.size(); i++) {
		const OpenDatabaseInfo& info = open.at(i);
		const QString label = openDatabaseLabel(info);
		databaseCombo->addItem(label, info.key);
		databaseCombo->setItemData(i, info.path, Qt::ToolTipRole);
		if (info.key == previous) {
			previousIndex = i;
		}
		if (!desired.isEmpty()
			&& (info.name == desired || info.key == desired || label == desired)) {
			preferred = i;
		}
	}

	int selected = preferred >= 0 ? preferred : previousIndex;
	if (selected < 0 && databaseCombo->count() > 0) {
		selected = 0;
	}
	databaseCombo->setCurrentIndex(selected);
	databaseCombo->setEnabled(!open.isEmpty());

	const QString key = selected >= 0
		? databaseCombo->itemData(selected).toString() : QString();
	if (widget) {
		widget->setSelectedDatabaseKey(key);
	}
	if (selected >= 0 && q->context()) {
		// Запоминаем фактически выбранную базу, даже если она подставилась
		// автоматически при первом открытии: состояние переживёт перезапуск.
		const QString label = databaseCombo->itemText(selected);
		if (q->context()->variable(kDatabaseVariable).toString() != label) {
			const bool previousApplying = applying;
			applying = true;
			q->setDocumentVariable(kDatabaseVariable, label);
			applying = previousApplying;
		}
	}
}

void DatabaseQueryDocument::Private::selectDatabaseByValue(const QString& value,
	bool openIfKnown) {
	if (value.isEmpty()) {
		refreshDatabaseCombo();
		return;
	}

	if (openIfKnown && databases) {
		bool isOpen = false;
		for (const auto& info : databases->openDatabases()) {
			if (info.name == value || info.key == value
				|| openDatabaseLabel(info) == value) {
				isOpen = true;
				break;
			}
		}
		if (!isOpen && databases->database(value)) {
			// База сохранена в документе, но после перезапуска ещё не
			// открыта: открываем её, чтобы она появилась в списке.
			databases->connection(value);
		}
	}
	refreshDatabaseCombo();
}

DatabaseQueryDocument::DatabaseQueryDocument(QWidget* parent)
	: DatabaseQueryDocument(nullptr, nullptr, nullptr, parent) {
}

DatabaseQueryDocument::DatabaseQueryDocument(DatabasesService* databases,
	const LanguageService* languages, FormatterPluginManager* formatters,
	QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	d->databases = databases;

	setTitle(tr("Запрос к базе данных"));
	setGlyph(QStringLiteral("🔎"));

	d->widget = new DatabaseQueryWidget(databases, this);
	d->editor = d->widget->editor();
	d->editor->setLanguageService(languages);
	d->editor->setFormatterManager(formatters);
	if (languages) {
		if (const HighlightLanguage* sql = languages->language(QStringLiteral("sql"))) {
			d->editor->setHighlightingLanguage(sql);
			d->editor->setHighlightingEnabled(true);
		}
	}
	d->editor->setPlaceholderText(tr("Введите SQL-запрос и нажмите F5"));

	d->createRibbon();

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	layout->addWidget(d->ribbon, 0);
	layout->addWidget(d->widget, 1);

	d->searchBar = d->createSearchBar();
	if (auto* widgetLayout = qobject_cast<QVBoxLayout*>(d->widget->layout())) {
		widgetLayout->addWidget(d->searchBar, 0);
	}

	// Горячие клавиши действуют, только когда фокус внутри документа: F5 в
	// проводнике и других документах остаётся их собственным действием.
	const auto addExecuteShortcut = [this](const QString& sequence,
		const char* objectName) {
		auto* shortcut = new QShortcut(QKeySequence(sequence), this);
		shortcut->setObjectName(QString::fromLatin1(objectName));
		shortcut->setContext(Qt::WidgetWithChildrenShortcut);
		connect(shortcut, &QShortcut::activated, this, [this] {
			executeQuery();
		});
	};
	addExecuteShortcut(QStringLiteral("F5"), "DatabaseQueryExecuteF5Shortcut");
	addExecuteShortcut(QStringLiteral("Alt+X"), "DatabaseQueryExecuteAltXShortcut");

	connect(d->databaseCombo, &QComboBox::currentIndexChanged, this,
		[this](int index) {
			if (d->applying) {
				return;
			}
			const QString key = index >= 0
				? d->databaseCombo->itemData(index).toString() : QString();
			if (d->widget) {
				d->widget->setSelectedDatabaseKey(key);
			}
			d->applying = true;
			setDocumentVariable(kDatabaseVariable,
				index >= 0 ? d->databaseCombo->itemText(index) : QString());
			d->applying = false;
			emit propertiesChanged();
		});

	if (databases) {
		connect(databases, &DatabasesService::openDatabasesChanged, this,
			[this] {
				d->refreshDatabaseCombo();
			});
		// Реестр мог измениться (например, перечитывание): подписи алиасов
		// у открытых соединений тоже могли смениться.
		connect(databases, &DatabasesService::databasesChanged, this,
			[this] {
				d->refreshDatabaseCombo();
			});
	}

	connect(d->widget, &DatabaseQueryWidget::executed, this,
		[this](bool success, int, const QString& message) {
			if (!success) {
				if (const auto context = this->context()) {
					if (auto* controller = context->commandController()) {
						controller->printError(tr("database-query: %1").arg(message));
					}
				}
			}
			emit propertiesChanged();
		});
	connect(d->widget, &DatabaseQueryWidget::openInEditorRequested, this,
		[this](const QString& text) {
			d->openInEditor(text);
		});

	connect(d->editor, &PagedTextEditor::contentChanged, this, [this] {
		d->onEditorContentChanged();
	});
	connect(d->editor, &PagedTextEditor::modifiedChanged, this,
		[this](bool modified) {
			setModified(modified);
			d->updateEditButtons();
			emit propertiesChanged();
		});
	connect(d->editor, &PagedTextEditor::undoAvailableChanged, this, [this](bool) {
		d->updateEditButtons();
	});
	connect(d->editor, &PagedTextEditor::redoAvailableChanged, this, [this](bool) {
		d->updateEditButtons();
	});
	connect(d->editor, &PagedTextEditor::cursorPositionChanged, this,
		[this](int, int) {
			d->updateEditButtons();
		});
	connect(d->editor, &PagedTextEditor::bufferWriteAccessChanged, this,
		[this](bool) {
			d->updateBufferAccess();
			emit propertiesChanged();
		});
	connect(d->editor, &PagedTextEditor::highlightingChanged, this, [this] {
		d->updateHighlightButton();
		d->updateFormatButton();
	});
	connect(d->editor, &PagedTextEditor::highlightingEnabledChanged, this,
		[this](bool) {
			d->updateHighlightButton();
		});
	connect(d->editor, &PagedTextEditor::formattingStarted, this, [this] {
		d->updateFormatButton();
	});
	connect(d->editor, &PagedTextEditor::formattingFinished, this, [this](bool) {
		d->updateFormatButton();
	});
	connect(d->editor, &PagedTextEditor::formattingFailed, this,
		[this](const QString& errorMessage) {
			d->updateFormatButton();
			QMessageBox::warning(this, tr("Форматирование"), errorMessage);
		});
	connect(d->editor, &PagedTextEditor::saved, this,
		[this](const QString&, bool success, const QString& errorMessage) {
			if (!success) {
				QMessageBox::warning(this, tr("Сохранение файла"), errorMessage);
			}
			d->updateEditButtons();
			emit propertiesChanged();
		});
	connect(d->editor, &PagedTextEditor::indexingFinished, this,
		[this](bool, const QString&) {
			d->updateEditButtons();
			emit propertiesChanged();
		});
	connect(d->editor, &PagedTextEditor::searchCountChanged, this,
		[this](int count) {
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

	d->refreshDatabaseCombo();
	d->updateFormatButton();
	d->updateHighlightButton();
	d->updateEditButtons();
	setFocusProxy(d->editor);
}

DatabaseQueryDocument::~DatabaseQueryDocument() = default;

DatabaseQueryWidget* DatabaseQueryDocument::widget() const {
	return d->widget;
}

PagedTextEditor* DatabaseQueryDocument::editor() const {
	return d->editor;
}

QComboBox* DatabaseQueryDocument::databaseCombo() const {
	return d->databaseCombo;
}

bool DatabaseQueryDocument::executeQuery() {
	return d->widget && d->widget->execute();
}

QWidget* DatabaseQueryDocument::createPropertiesEditor(QWidget* parent) {
	auto* editor = DocumentWidget::createPropertiesEditor(parent);
	auto* form = qobject_cast<QFormLayout*>(editor->layout());
	if (!form) {
		return editor;
	}

	const QString database = d->databaseCombo && d->databaseCombo->currentIndex() >= 0
		? d->databaseCombo->currentText() : tr("не выбрано");
	auto* databaseLabel = new QLabel(database, editor);
	databaseLabel->setObjectName(QStringLiteral("DatabaseQueryDatabaseValue"));
	databaseLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

	auto* pathLabel = new QLabel(d->path.isEmpty()
		? QStringLiteral("—") : QDir::toNativeSeparators(d->path), editor);
	pathLabel->setObjectName(QStringLiteral("DatabaseQueryPathValue"));
	pathLabel->setWordWrap(true);
	pathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);

	const int rows = d->widget && d->widget->resultTable()
		? d->widget->resultTable()->rowCount() : 0;
	auto* rowsLabel = new QLabel(QString::number(rows), editor);
	auto* languageLabel = new QLabel(QStringLiteral("SQL"), editor);

	form->addRow(tr("База данных:"), databaseLabel);
	form->addRow(tr("Файл запроса:"), pathLabel);
	form->addRow(tr("Язык:"), languageLabel);
	form->addRow(tr("Строк результата:"), rowsLabel);
	return editor;
}

QList<DocumentPropertyGroup> DatabaseQueryDocument::createPropertyGroups(QWidget* parent) {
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

	return { search };
}

void DatabaseQueryDocument::refresh() {
	d->refreshDatabaseCombo();
	emit propertiesChanged();
}

bool DatabaseQueryDocument::save() {
	if (d->sharedBuffer && d->path.isEmpty()) {
		if (!d->editor->hasBufferWriteAccess()) {
			return false;
		}
		d->editor->markContentSaved();
		setModified(false);
		return true;
	}

	QString target = d->path;
	if (target.isEmpty()) {
		target = QFileDialog::getSaveFileName(this, tr("Сохранить файл"),
			QDir::current().filePath(QStringLiteral("query.sql")),
			tr("SQL-файлы (*.sql);;Все файлы (*.*)"));
		if (target.isEmpty()) {
			return false;
		}
	}
	return d->saveToPath(target);
}

void DatabaseQueryDocument::flushDocumentVariables() {
	if (!d->editor) {
		return;
	}

	// MainWindow вызывает flushDocumentVariables() перед сохранением сессий
	// документов. Текст запроса и выбранная база должны быть в контексте,
	// чтобы следующий запуск восстановил документ вместе с данными.
	const bool previousApplying = d->applying;
	d->applying = true;
	setDocumentVariable(kQueryVariable, d->editor->text());
	if (d->databaseCombo && d->databaseCombo->currentIndex() >= 0) {
		setDocumentVariable(kDatabaseVariable, d->databaseCombo->currentText());
	}
	d->applying = previousApplying;
}

bool DatabaseQueryDocument::maybeClose() {
	if (auto* application = QCoreApplication::instance()) {
		if (application->property("redcomplex.applicationClosing").toBool()) {
			// При завершении приложения документы восстанавливаются из сессии
			// (как text-editor): диалог не показывается.
			flushDocumentVariables();
			return true;
		}
	}

	return DocumentWidget::maybeClose();
}

void DatabaseQueryDocument::onContextAttached() {
	if (auto* controller = context() ? context()->commandController() : nullptr) {
		d->editor->setBackgroundTaskRegistry(controller->backgroundTasks());
	}

	// Переменные состояния создаются при отсутствии: так у документа
	// появляется место для текста запроса и выбранной базы.
	const QString savedQuery = variable(kQueryVariable, QString()).toString();
	const QString savedDatabase = variable(kDatabaseVariable, QString()).toString();
	if (!savedQuery.isEmpty()) {
		applyDocumentVariable(kQueryVariable, savedQuery);
	}
	if (!savedDatabase.isEmpty()) {
		applyDocumentVariable(kDatabaseVariable, savedDatabase);
	}
	d->refreshDatabaseCombo();
}

void DatabaseQueryDocument::applyDocumentVariable(const QString& name,
	const QVariant& value) {
	if (name == kQueryVariable) {
		const QString text = value.toString();
		if (!d->editor || d->editor->text() == text) {
			return;
		}
		const bool previous = d->applying;
		d->applying = true;
		d->editor->setText(text);
		d->editor->markContentSaved();
		d->applying = previous;
		setModified(false);
		d->updateEditButtons();
		emit propertiesChanged();
		return;
	}

	if (name == kDatabaseVariable) {
		if (d->applying) {
			return;
		}
		d->selectDatabaseByValue(value.toString(), /*openIfKnown*/ true);
	}
}

void DatabaseQueryDocument::onGlobalTextFontChanged(int fontSize, const QString& fontFamily,
	bool initial) {
	DocumentWidget::onGlobalTextFontChanged(fontSize, fontFamily, initial);
	applyTextFontToEditor(d->editor, fontSize, fontFamily, initial);
}

void DatabaseQueryDocument::onContextVariableChanged(const QString& name,
	const QVariant& value) {
	if (d->applying) {
		return;
	}

	// Метаданные типа применяют переменные через applyDocumentVariable();
	// эта реакция нужна и без зарегистрированных метаданных (например, в
	// тестах или при прямом вызове команды).
	if (name == kQueryVariable) {
		if (d->editor && d->editor->text() != value.toString()) {
			applyDocumentVariable(name, value);
		}
	}
	else if (name == kDatabaseVariable) {
		d->selectDatabaseByValue(value.toString(), /*openIfKnown*/ true);
	}
}

QList<DocumentVariable> DatabaseQueryDocumentMetadata::variables() const {
	return {
		{ QStringLiteral("query"), { QString::fromLatin1(DocumentVariableMime::kText) } },
		{ QStringLiteral("database"), { QString::fromLatin1(DocumentVariableMime::kText) } },
	};
}

QStringList DatabaseQueryDocumentMetadata::restoreVariables() const {
	return { QStringLiteral("query"), QStringLiteral("database") };
}
