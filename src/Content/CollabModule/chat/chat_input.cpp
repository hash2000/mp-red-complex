#include "Content/CollabModule/chat/chat_input.h"

#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"
#include "Libs/BaseWidgets/widgets/glyph_tool_button.h"

#include <QAction>
#include <QClipboard>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDialog>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMimeData>
#include <QPushButton>
#include <QScrollArea>
#include <QTabWidget>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

namespace {

/// Клавиша отправки: Enter без модификаторов отправляет сообщение.
///
/// Shift+Enter и Ctrl+Enter остаются редактору — он переносит строку.
bool isSendKey(const QKeyEvent* event) {
	if (event->key() != Qt::Key_Return && event->key() != Qt::Key_Enter) {
		return false;
	}

	return (event->modifiers()
		& (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier)) == 0;
}

const QStringList& supportedEmojis() {
	static const QStringList emojis = {
		QStringLiteral("😀"), QStringLiteral("😃"), QStringLiteral("😄"),
		QStringLiteral("😁"), QStringLiteral("😆"), QStringLiteral("😅"),
		QStringLiteral("😂"), QStringLiteral("🙂"), QStringLiteral("😉"),
		QStringLiteral("😊"), QStringLiteral("😇"), QStringLiteral("🥰"),
		QStringLiteral("😍"), QStringLiteral("🤩"), QStringLiteral("😘"),
		QStringLiteral("😎"), QStringLiteral("🤔"), QStringLiteral("🤨"),
		QStringLiteral("😐"), QStringLiteral("😴"), QStringLiteral("😢"),
		QStringLiteral("😭"), QStringLiteral("😤"), QStringLiteral("😡"),
		QStringLiteral("🤯"), QStringLiteral("😱"), QStringLiteral("🥳"),
		QStringLiteral("🥲"), QStringLiteral("🙌"), QStringLiteral("👍"),
		QStringLiteral("👎"), QStringLiteral("👏"), QStringLiteral("🙏"),
		QStringLiteral("🤝"), QStringLiteral("💪"), QStringLiteral("👀"),
		QStringLiteral("🔥"), QStringLiteral("❤️"), QStringLiteral("🧡"),
		QStringLiteral("💛"), QStringLiteral("💚"), QStringLiteral("💙"),
		QStringLiteral("💜"), QStringLiteral("✨"), QStringLiteral("🎉"),
		QStringLiteral("🎁"), QStringLiteral("🚀"), QStringLiteral("⭐"),
		QStringLiteral("⚡"), QStringLiteral("🍕"), QStringLiteral("☕"),
		QStringLiteral("🌙"), QStringLiteral("☀️"), QStringLiteral("✅"),
		QStringLiteral("❌"), QStringLiteral("❗"), QStringLiteral("❓"),
		QStringLiteral("🤷"), QStringLiteral("🤦"), QStringLiteral("🤗"),
	};
	return emojis;
}

bool isImageSuffix(const QString& path) {
	static const QStringList suffixes = {
		QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
		QStringLiteral("bmp"), QStringLiteral("gif"), QStringLiteral("webp"),
		QStringLiteral("svg"), QStringLiteral("ico"), QStringLiteral("avif")
	};
	return suffixes.contains(QFileInfo(path).suffix().toLower());
}

bool isVideoSuffix(const QString& path) {
	static const QStringList suffixes = {
		QStringLiteral("mp4"), QStringLiteral("m4v"), QStringLiteral("webm"),
		QStringLiteral("mkv"), QStringLiteral("avi"), QStringLiteral("mov"),
		QStringLiteral("wmv"), QStringLiteral("flv")
	};
	return suffixes.contains(QFileInfo(path).suffix().toLower());
}

QString cleanAlt(const QString& name) {
	QString alt = name;
	alt.replace(QLatin1Char('['), QLatin1Char('('));
	alt.replace(QLatin1Char(']'), QLatin1Char(')'));
	alt.remove(QLatin1Char('\n'));
	return alt;
}

QString localFileMarkdown(const QString& filePath) {
	const QString alt = cleanAlt(QFileInfo(filePath).completeBaseName());
	if (isVideoSuffix(filePath)) {
		return QStringLiteral("!video[%1](%2)").arg(alt, filePath);
	}
	return QStringLiteral("![%1](%2)").arg(alt, filePath);
}

/// Подкласс редактора, перехватывающий клавиши, меню, DnD и контекстное меню
/// напрямую: QAbstractScrollArea передаёт часть событий viewport'а вызовом
/// виртуальных методов напрямую, минуя eventFilter на виджете редактора.
class ChatInputEditor final : public PagedTextEditor {
public:
	using PagedTextEditor::PagedTextEditor;

	std::function<bool(QKeyEvent*)> keyHandler;
	std::function<void(QContextMenuEvent*)> contextMenuHandler;
	std::function<bool(QDragMoveEvent*)> dragHandler;
	std::function<bool(QDropEvent*)> dropHandler;

protected:
	void keyPressEvent(QKeyEvent* event) override {
		if (keyHandler && keyHandler(event)) {
			event->accept();
			return;
		}
		PagedTextEditor::keyPressEvent(event);
	}

	void contextMenuEvent(QContextMenuEvent* event) override {
		if (contextMenuHandler) {
			contextMenuHandler(event);
			return;
		}
		PagedTextEditor::contextMenuEvent(event);
	}

	void dragEnterEvent(QDragEnterEvent* event) override {
		if (dragHandler && dragHandler(event)) {
			event->acceptProposedAction();
			return;
		}
		event->ignore();
	}

	void dragMoveEvent(QDragMoveEvent* event) override {
		if (dragHandler && dragHandler(event)) {
			event->acceptProposedAction();
			return;
		}
		event->ignore();
	}

	void dropEvent(QDropEvent* event) override {
		if (dropHandler && dropHandler(event)) {
			event->acceptProposedAction();
			return;
		}
		event->ignore();
	}
};

} // namespace

class ChatInput::Private {
public:
	ChatInput* q = nullptr;
	ChatInputEditor* editor = nullptr;
	GlyphToolButton* menuButton = nullptr;
	GlyphToolButton* emojiButton = nullptr;
	GlyphToolButton* sendButton = nullptr;
	QHBoxLayout* layout = nullptr;
	int minLines = 1;
	int maxLines = 8;
	int lastHeight = 0;
	ChatTheme theme;
	FileMediaHandler fileMediaHandler;
	ClipboardImageHandler imageMediaHandler;
	StickerPacksLoader stickerLoader;

	void setupEditor();
	void applyTheme();
	void openMenu();
	void openContextMenu(const QPoint& globalPos);
	void applyHeight();
	int lineHeight() const;
	void submit();
	void insertInline(const QString& text);
	bool canDropMime(const QMimeData* mime) const;
	bool handleDropMime(const QMimeData* mime);
};

void ChatInput::Private::setupEditor() {
	editor->setObjectName(QStringLiteral("ChatInputEditor"));
	editor->setWordWrap(true);
	editor->setLineNumbersVisible(false);
	editor->setBlockHighlightEnabled(false);
	editor->setCursorLineHighlightEnabled(false);
	editor->setFoldingEnabled(false);
	editor->setTabWidth(2);
	editor->setPlaceholderText(QStringLiteral("Сообщение…"));
	editor->setFrameShape(QFrame::NoFrame);
	editor->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	editor->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	editor->setAcceptDrops(true);
	editor->viewport()->setAcceptDrops(true);
}

void ChatInput::Private::applyTheme() {
	if (!editor || !menuButton || !sendButton) {
		return;
	}

	editor->setStyleSheet(QStringLiteral(
		"PagedTextEditor#ChatInputEditor { background:%1; border:none; }")
		.arg(theme.inputBackground.name()));
	q->setStyleSheet(QStringLiteral(
		"#ChatInputRoot { background:%1; border:1px solid %2; border-radius:%3px; }")
		.arg(theme.inputBackground.name(), theme.inputBorder.name())
		.arg(theme.cornerRadius));
}

int ChatInput::Private::lineHeight() const {
	return qMax(1, editor->fontMetrics().height());
}

ChatInput::ChatInput(QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	setObjectName(QStringLiteral("ChatInputRoot"));
	setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

	d->layout = new QHBoxLayout(this);
	d->layout->setContentsMargins(6, 4, 6, 4);
	d->layout->setSpacing(4);

	// Кнопка с меню вверх: медиа, эмодзи/стикеры, вставка, внешний редактор.
	d->menuButton = new GlyphToolButton(QStringLiteral("＋"),
		QStringLiteral("Ещё"), this, "ChatInputMenuButton");
	d->menuButton->setPopupMode(QToolButton::InstantPopup);
	d->layout->addWidget(d->menuButton, 0, Qt::AlignBottom);

	d->emojiButton = new GlyphToolButton(QStringLiteral("😊"),
		QStringLiteral("Эмодзи и стикеры"), this, "ChatInputEmojiButton");
	d->emojiButton->setObjectName(QStringLiteral("ChatInputEmojiButton"));
	d->layout->addWidget(d->emojiButton, 0, Qt::AlignBottom);

	auto* editor = new ChatInputEditor(this);
	d->editor = editor;
	d->setupEditor();
	editor->keyHandler = [this](QKeyEvent* event) {
		if (event->matches(QKeySequence::Paste) && !d->editor->isReadOnly()) {
			pasteFromClipboard();
			return true;
		}
		if (isSendKey(event)) {
			d->submit();
			return true;
		}
		return false;
	};
	editor->contextMenuHandler = [this](QContextMenuEvent* event) {
		showContextMenu(event->globalPos());
		event->accept();
	};
	editor->dragHandler = [this, editor](QDragMoveEvent* event) {
		return !editor->isReadOnly() && canDropMedia(event->mimeData());
	};
	editor->dropHandler = [this, editor](QDropEvent* event) {
		return !editor->isReadOnly() && dropMedia(event->mimeData());
	};
	d->layout->addWidget(d->editor, 1);

	d->sendButton = new GlyphToolButton(QStringLiteral("➤"),
		QStringLiteral("Отправить (Enter)"), this, "ChatInputSendButton");
	d->layout->addWidget(d->sendButton, 0, Qt::AlignBottom);

	connect(d->sendButton, &QToolButton::clicked, this, [this] {
		d->submit();
	});
	connect(d->menuButton, &QToolButton::clicked, this, [this] {
		d->openMenu();
	});
	connect(d->emojiButton, &QToolButton::clicked, this, [this] {
		openEmojiStickerPicker();
	});
	connect(d->editor, &PagedTextEditor::contentChanged, this, [this] {
		d->applyHeight();
	});

	d->applyTheme();
	d->applyHeight();
}

ChatInput::~ChatInput() = default;

void ChatInput::Private::submit() {
	const QString body = editor->text().trimmed();
	if (body.isEmpty() || editor->isReadOnly()) {
		return;
	}

	emit q->submitRequested(body);
}

void ChatInput::Private::insertInline(const QString& text) {
	if (editor->isReadOnly() || text.isEmpty()) {
		return;
	}
	editor->setFocus(Qt::OtherFocusReason);
	editor->insertText(text);
	applyHeight();
}

bool ChatInput::Private::canDropMime(const QMimeData* mime) const {
	if (!mime) {
		return false;
	}
	if (mime->hasImage() && imageMediaHandler) {
		return true;
	}
	if (!mime->hasUrls()) {
		return false;
	}
	for (const auto& url : mime->urls()) {
		if (!url.isLocalFile()) {
			continue;
		}
		const QString path = url.toLocalFile();
		if (isImageSuffix(path) || isVideoSuffix(path)) {
			return true;
		}
	}
	return false;
}

bool ChatInput::Private::handleDropMime(const QMimeData* mime) {
	if (!mime || !canDropMime(mime)) {
		return false;
	}
	if (mime->hasUrls()) {
		bool inserted = false;
		const auto urls = mime->urls();
		const int limit = qMin(20, urls.size());
		for (int i = 0; i < limit; i++) {
			const QUrl& url = urls.at(i);
			if (!url.isLocalFile()) {
				continue;
			}
			const QString path = url.toLocalFile();
			if ((isImageSuffix(path) || isVideoSuffix(path))
				&& q->insertFileMedia(path)) {
				inserted = true;
			}
		}
		if (inserted) {
			return true;
		}
	}
	if (mime->hasImage() && imageMediaHandler && !q->isReadOnly()) {
		QImage image = qvariant_cast<QImage>(mime->imageData());
		if (image.isNull()) {
			image = QGuiApplication::clipboard()->image();
		}
		if (!image.isNull()) {
			QString error;
			const QString snippet = imageMediaHandler(image, &error);
			if (snippet.isEmpty()) {
				emit q->mediaError(error.isEmpty()
					? QStringLiteral("Не удалось сохранить перетащенную картинку.")
					: error);
				return false;
			}
			q->insertMediaMarkdown(snippet);
			return true;
		}
	}
	return false;
}

void ChatInput::Private::openMenu() {
	QMenu menu(q);

	QAction* imageAction = menu.addAction(QStringLiteral("Изображение…"));
	imageAction->setObjectName(QStringLiteral("ChatMenuInsertImage"));
	QObject::connect(imageAction, &QAction::triggered, q, [this] {
		const QString path = QFileDialog::getOpenFileName(q,
			QStringLiteral("Выберите изображение"), QString(),
			QStringLiteral("Изображения (*.png *.jpg *.jpeg *.bmp *.gif *.webp *.svg)"));
		if (!path.isEmpty()) {
			q->insertFileMedia(path);
		}
	});
	QAction* videoAction = menu.addAction(QStringLiteral("Видео…"));
	videoAction->setObjectName(QStringLiteral("ChatMenuInsertVideo"));
	QObject::connect(videoAction, &QAction::triggered, q, [this] {
		const QString path = QFileDialog::getOpenFileName(q,
			QStringLiteral("Выберите видео"), QString(),
			QStringLiteral("Видео (*.mp4 *.m4v *.webm *.mkv *.avi *.mov *.wmv)"));
		if (!path.isEmpty()) {
			q->insertFileMedia(path);
		}
	});
	menu.addSeparator();
	QAction* emojiAction = menu.addAction(QStringLiteral("Эмодзи и стикеры"));
	QObject::connect(emojiAction, &QAction::triggered, q, [this] {
		q->openEmojiStickerPicker();
	});
	QAction* pasteAction = menu.addAction(QStringLiteral("Вставить"));
	pasteAction->setEnabled(!q->isReadOnly() && q->canPasteFromClipboard());
	QObject::connect(pasteAction, &QAction::triggered, q, [this] {
		q->pasteFromClipboard();
	});
	menu.addSeparator();
	QAction* edit = menu.addAction(QStringLiteral("Редактировать"));
	edit->setEnabled(true);
	QObject::connect(edit, &QAction::triggered, q, [this] {
		emit q->editRequested(editor->text());
	});
	QAction* clear = menu.addAction(QStringLiteral("Очистить"));
	clear->setEnabled(!editor->text().isEmpty());
	QObject::connect(clear, &QAction::triggered, q, [this] {
		editor->setText(QString());
	});

	const QPoint anchor = menuButton->mapToGlobal(QPoint(0, 0));
	const int menuHeight = menu.sizeHint().height();
	const QPoint position(anchor.x(), anchor.y() - menuHeight);
	menu.exec(position);
}

void ChatInput::Private::openContextMenu(const QPoint& globalPos) {
	QMenu menu(q);
	const bool readOnly = editor->isReadOnly();
	QAction* undoAction = menu.addAction(QStringLiteral("Отменить"));
	undoAction->setEnabled(editor->canUndo() && !readOnly);
	QObject::connect(undoAction, &QAction::triggered, q, [this] { editor->undo(); });
	QAction* redoAction = menu.addAction(QStringLiteral("Повторить"));
	redoAction->setEnabled(editor->canRedo() && !readOnly);
	QObject::connect(redoAction, &QAction::triggered, q, [this] { editor->redo(); });
	menu.addSeparator();
	QAction* cutAction = menu.addAction(QStringLiteral("Вырезать"));
	cutAction->setEnabled(!readOnly && editor->hasSelection());
	QObject::connect(cutAction, &QAction::triggered, q, [this] { editor->cut(); });
	QAction* copyAction = menu.addAction(QStringLiteral("Копировать"));
	copyAction->setEnabled(true);
	QObject::connect(copyAction, &QAction::triggered, q, [this] { editor->copy(); });
	QAction* pasteAction = menu.addAction(QStringLiteral("Вставить"));
	pasteAction->setObjectName(QStringLiteral("ChatContextPasteAction"));
	pasteAction->setShortcut(QKeySequence(QKeySequence::Paste));
	pasteAction->setEnabled(!readOnly && q->canPasteFromClipboard());
	QObject::connect(pasteAction, &QAction::triggered, q, [this] {
		q->pasteFromClipboard();
	});
	menu.addSeparator();
	QAction* selectAllAction = menu.addAction(QStringLiteral("Выделить всё"));
	QObject::connect(selectAllAction, &QAction::triggered, q, [this] {
		editor->selectAll();
	});
	menu.exec(globalPos);
}

void ChatInput::Private::applyHeight() {
	if (!editor) {
		return;
	}

	const int width = qMax(1, editor->width());
	const int content = editor->contentHeightForWidth(width);
	const int line = lineHeight();
	const int minimum = line * qMax(1, minLines) + 2;
	const int maximum = line * qMax(minLines, maxLines) + 2;
	const int target = qBound(minimum, content + 2, maximum);

	editor->setFixedHeight(target);
	if (target != lastHeight) {
		lastHeight = target;
		q->updateGeometry();
		emit q->heightChanged(q->preferredHeight());
	}
}

QString ChatInput::text() const {
	return d->editor->text();
}

void ChatInput::setText(const QString& text) {
	d->editor->setText(text);
	d->applyHeight();
}

void ChatInput::clear() {
	d->editor->setText(QString());
	d->applyHeight();
}

void ChatInput::setPlaceholderText(const QString& text) {
	d->editor->setPlaceholderText(text);
}

void ChatInput::setReadOnly(bool readOnly) {
	d->editor->setReadOnly(readOnly);
	d->sendButton->setEnabled(!readOnly);
	d->menuButton->setEnabled(!readOnly);
	d->emojiButton->setEnabled(!readOnly);
}

bool ChatInput::isReadOnly() const {
	return d->editor->isReadOnly();
}

void ChatInput::setTheme(const ChatTheme& theme) {
	d->theme = theme;
	d->applyTheme();
}

void ChatInput::resizeEvent(QResizeEvent* event) {
	QWidget::resizeEvent(event);
	d->applyHeight();
}

void ChatInput::setLanguageService(const LanguageService* service) {
	d->editor->setLanguageService(service);
	if (!service) {
		return;
	}

	const HighlightLanguage* markdown =
		service->language(QStringLiteral("markdown"));
	if (markdown) {
		d->editor->setHighlightingLanguage(markdown);
	}
}

void ChatInput::setLinesPerHeight(int minLines, int maxLines) {
	d->minLines = qMax(1, minLines);
	d->maxLines = qMax(d->minLines, maxLines);
	d->applyHeight();
}

int ChatInput::preferredHeight() const {
	const int line = d->lineHeight();
	const int height = d->editor->height() + d->layout->contentsMargins().top()
		+ d->layout->contentsMargins().bottom();
	return qMax(line + 8, height);
}

void ChatInput::setMediaHandlers(FileMediaHandler fileHandler,
	ClipboardImageHandler imageHandler) {
	d->fileMediaHandler = std::move(fileHandler);
	d->imageMediaHandler = std::move(imageHandler);
}

void ChatInput::setStickerPacksLoader(StickerPacksLoader loader) {
	d->stickerLoader = std::move(loader);
}

bool ChatInput::insertFileMedia(const QString& filePath) {
	if (isReadOnly() || filePath.trimmed().isEmpty()) {
		return false;
	}
	if (!d->fileMediaHandler) {
		insertMediaMarkdown(localFileMarkdown(filePath));
		return true;
	}
	QString error;
	const QString snippet = d->fileMediaHandler(filePath, &error);
	if (snippet.isEmpty()) {
		emit mediaError(error.isEmpty()
			? QStringLiteral("Не удалось добавить медиафайл: %1").arg(filePath)
			: error);
		return false;
	}
	insertMediaMarkdown(snippet);
	return true;
}

void ChatInput::insertMediaMarkdown(const QString& snippet) {
	const QString block = snippet.trimmed();
	if (isReadOnly() || block.isEmpty()) {
		return;
	}
	const int line = d->editor->cursorLine();
	const int column = d->editor->cursorColumn();
	const QStringList lines = d->editor->text().split(QLatin1Char('\n'));
	const bool afterTextOnLine = line >= 0 && line < lines.size()
		&& column > 0;
	QString insertion = afterTextOnLine ? QLatin1Char('\n') + block : block;
	insertion.append(QLatin1Char('\n'));
	d->editor->setFocus(Qt::OtherFocusReason);
	d->editor->insertText(insertion);
	d->applyHeight();
}

void ChatInput::showContextMenu(const QPoint& globalPos) {
	d->openContextMenu(globalPos);
}

bool ChatInput::canDropMedia(const QMimeData* mime) const {
	if (isReadOnly()) {
		return false;
	}
	return d->canDropMime(mime);
}

bool ChatInput::dropMedia(const QMimeData* mime) {
	if (isReadOnly()) {
		return false;
	}
	return d->handleDropMime(mime);
}

bool ChatInput::canPasteFromClipboard() const {
	const QClipboard* clipboard = QGuiApplication::clipboard();
	const QMimeData* mime = clipboard ? clipboard->mimeData() : nullptr;
	if (!mime) {
		return false;
	}
	if (mime->hasImage() && d->imageMediaHandler) {
		return true;
	}
	if (mime->hasUrls()) {
		for (const auto& url : mime->urls()) {
			if (url.isLocalFile() && (isImageSuffix(url.toLocalFile())
				|| isVideoSuffix(url.toLocalFile()))) {
				return true;
			}
		}
	}
	return !clipboard->text().isEmpty();
}

bool ChatInput::pasteFromClipboard() {
	if (isReadOnly()) {
		return false;
	}
	const QClipboard* clipboard = QGuiApplication::clipboard();
	if (!clipboard) {
		return false;
	}
	const QMimeData* mime = clipboard->mimeData();

	// Приоритет у картинки: браузеры и скриншоты кладут одновременно HTML/текст,
	// а пользователь ожидает именно изображение.
	if (mime && mime->hasImage() && d->imageMediaHandler) {
		QImage image = qvariant_cast<QImage>(mime->imageData());
		if (image.isNull()) {
			image = clipboard->image();
		}
		if (!image.isNull()) {
			QString error;
			const QString snippet = d->imageMediaHandler(image, &error);
			if (snippet.isEmpty()) {
				emit mediaError(error.isEmpty()
					? QStringLiteral("Не удалось вставить картинку из буфера обмена.")
					: error);
				return false;
			}
			insertMediaMarkdown(snippet);
			return true;
		}
	}

	if (mime && mime->hasUrls()) {
		bool inserted = false;
		for (const auto& url : mime->urls()) {
			if (url.isLocalFile() && (isImageSuffix(url.toLocalFile())
				|| isVideoSuffix(url.toLocalFile()))
				&& insertFileMedia(url.toLocalFile())) {
				inserted = true;
			}
		}
		if (inserted) {
			return true;
		}
	}

	if (!clipboard->text().isEmpty()) {
		d->editor->paste();
		d->applyHeight();
		return true;
	}
	return false;
}

void ChatInput::openEmojiStickerPicker() {
	if (isReadOnly()) {
		return;
	}
	auto* picker = new QDialog(this, Qt::Popup | Qt::FramelessWindowHint);
	picker->setObjectName(QStringLiteral("ChatEmojiStickerPicker"));
	picker->setAttribute(Qt::WA_DeleteOnClose, true);
	picker->setModal(false);

	auto* outer = new QVBoxLayout(picker);
	outer->setContentsMargins(8, 8, 8, 8);
	outer->setSpacing(6);
	auto* tabs = new QTabWidget(picker);
	outer->addWidget(tabs);

	// Вкладка эмодзи: сетка кнопок внутри прокрутки.
	auto* emojiScroll = new QScrollArea(tabs);
	emojiScroll->setWidgetResizable(true);
	emojiScroll->setFrameShape(QFrame::NoFrame);
	auto* emojiHost = new QWidget(emojiScroll);
	auto* emojiGrid = new QGridLayout(emojiHost);
	emojiGrid->setContentsMargins(4, 4, 4, 4);
	emojiGrid->setSpacing(2);
	emojiGrid->setAlignment(Qt::AlignLeft | Qt::AlignTop);
	const auto& emojis = supportedEmojis();
	constexpr int kEmojiColumns = 8;
	for (int i = 0; i < emojis.size(); i++) {
		const QString emoji = emojis.at(i);
		auto* button = new QToolButton(emojiHost);
		button->setText(emoji);
		QFont font = button->font();
		font.setPointSize(font.pointSize() + 4);
		button->setFont(font);
		button->setFixedSize(38, 38);
		button->setCursor(Qt::PointingHandCursor);
		button->setProperty("chatEmoji", emoji);
		connect(button, &QToolButton::clicked, this, [this, emoji, picker] {
			d->insertInline(emoji);
			picker->close();
		});
		emojiGrid->addWidget(button, i / kEmojiColumns, i % kEmojiColumns,
			Qt::AlignLeft | Qt::AlignTop);
	}
	// Оставшееся место уходит за пределы сетки: эмодзи идут подряд слева сверху.
	emojiGrid->setRowStretch((emojis.size() + kEmojiColumns - 1) / kEmojiColumns, 1);
	emojiGrid->setColumnStretch(kEmojiColumns, 1);
	emojiScroll->setWidget(emojiHost);
	tabs->addTab(emojiScroll, QStringLiteral("Эмодзи"));

	// Вкладка стикеров: выбор пака и сетка картинок стикеров.
	auto* stickerPage = new QWidget(tabs);
	auto* stickerLayout = new QVBoxLayout(stickerPage);
	stickerLayout->setContentsMargins(4, 4, 4, 4);
	stickerLayout->setSpacing(6);
	auto* topRow = new QHBoxLayout();
	auto* packCombo = new QComboBox(stickerPage);
	packCombo->setObjectName(QStringLiteral("ChatStickerPackCombo"));
	topRow->addWidget(packCombo, 1);
	stickerLayout->addLayout(topRow);

	auto* stickerScroll = new QScrollArea(stickerPage);
	stickerScroll->setWidgetResizable(true);
	stickerScroll->setFrameShape(QFrame::NoFrame);
	stickerScroll->setMinimumHeight(220);
	stickerLayout->addWidget(stickerScroll, 1);

	const QVector<ChatStickerPackChoice> packs = d->stickerLoader
		? d->stickerLoader() : QVector<ChatStickerPackChoice>();
	for (const auto& pack : packs) {
		packCombo->addItem(pack.title.isEmpty() ? pack.name : pack.title);
	}

	const auto rebuildStickers = [this, packs, stickerScroll, packCombo, picker]() {
		const int index = packCombo->currentIndex();
		auto* host = new QWidget(stickerScroll);
		auto* grid = new QGridLayout(host);
		grid->setContentsMargins(8, 8, 8, 8);
		grid->setSpacing(6);
		grid->setAlignment(Qt::AlignLeft | Qt::AlignTop);
		if (index < 0 || index >= packs.size()) {
			auto* empty = new QLabel(tr("Стикер-паки пока пусты — создайте пак "
				"кнопкой «Стикер-паки…» ниже."), host);
			empty->setWordWrap(true);
			empty->setAlignment(Qt::AlignCenter);
			grid->addWidget(empty, 0, 0);
		}
		else {
			const auto& pack = packs.at(index);
			constexpr int kColumns = 4;
			for (int i = 0; i < pack.stickers.size(); i++) {
				const auto& sticker = pack.stickers.at(i);
				QString token = sticker.token;
				if (token.isEmpty()) {
					token = QStringLiteral(":") + pack.name + QLatin1Char('/')
						+ sticker.name + QLatin1Char(':');
				}
				auto* button = new QToolButton(host);
				button->setText(!sticker.emoji.isEmpty()
					? sticker.emoji : sticker.name);
				button->setToolTip(token);
				button->setProperty("chatStickerToken", token);
				if (!sticker.preview.isNull()) {
					button->setIcon(QIcon(sticker.preview));
					button->setIconSize(QSize(56, 56));
					button->setText(QString());
				}
				button->setFixedSize(84, 84);
				button->setCursor(Qt::PointingHandCursor);
				connect(button, &QToolButton::clicked, this,
					[this, token, picker] {
						// Стикер сразу уходит сообщением, а не вставляется в ввод.
						if (!isReadOnly()) {
							emit stickerSendRequested(token);
						}
						picker->close();
					});
				grid->addWidget(button, i / kColumns, i % kColumns,
					Qt::AlignLeft | Qt::AlignTop);
			}
			grid->setRowStretch((pack.stickers.size() + kColumns - 1) / kColumns, 1);
		}
		grid->setColumnStretch(4, 1);
		stickerScroll->setWidget(host);
	};

	connect(packCombo, &QComboBox::currentIndexChanged, this,
		[rebuildStickers](int) { rebuildStickers(); });
	rebuildStickers();
	tabs->addTab(stickerPage, QStringLiteral("Стикеры"));

	auto* manageButton = new QPushButton(QStringLiteral("Стикер-паки…"), picker);
	manageButton->setObjectName(QStringLiteral("ChatStickerManageButton"));
	manageButton->setToolTip(QStringLiteral("Создать и редактировать стикер-паки"));
	outer->addWidget(manageButton);
	connect(manageButton, &QPushButton::clicked, this, [this, picker] {
		picker->close();
		emit manageStickerPacksRequested();
	});

	const QSize hint = picker->sizeHint();
	const int pickerWidth = qBound(360, hint.width(), 480);
	const int pickerHeight = qBound(340, hint.height(), 460);
	picker->resize(pickerWidth, pickerHeight);
	const QPoint anchor = mapToGlobal(QPoint(0, 0));
	picker->move(qMax(0, anchor.x()), qMax(0, anchor.y() - pickerHeight - 6));
	picker->show();
}
