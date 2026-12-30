#include "Libs/ChatWidgets/chat_input.h"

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
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMimeData>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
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
	alt.remove(QLatin1Char('\r'));
	return alt;
}

QString localFileMarkdown(const QString& filePath) {
	const QFileInfo info(filePath);
	if (isVideoSuffix(filePath)) {
		return QStringLiteral("!video[%1](%2)").arg(
			cleanAlt(info.completeBaseName()), filePath);
	}
	if (isImageSuffix(filePath)) {
		return QStringLiteral("![%1](%2)").arg(
			cleanAlt(info.completeBaseName()), filePath);
	}
	return QStringLiteral("!file[%1](%2)").arg(cleanAlt(info.fileName()), filePath);
}

QString formatAttachmentSize(qint64 bytes) {
	if (bytes <= 0) {
		return QString();
	}
	if (bytes < 1024) {
		return QStringLiteral("%1 Б").arg(bytes);
	}
	if (bytes < 1024 * 1024) {
		return QStringLiteral("%1 КБ").arg(
			QString::number(bytes / 1024.0, 'f', 1));
	}
	return QStringLiteral("%1 МБ").arg(
		QString::number(bytes / (1024.0 * 1024.0), 'f', 1));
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
	struct PendingAttachment {
		quint64 id = 0;
		QString fileName;
		QString markdown;
		QPixmap preview;
		qint64 sizeBytes = 0;
	};

	ChatInput* q = nullptr;
	ChatInputEditor* editor = nullptr;
	GlyphToolButton* menuButton = nullptr;
	GlyphToolButton* emojiButton = nullptr;
	GlyphToolButton* sendButton = nullptr;
	QVBoxLayout* rootLayout = nullptr;
	QHBoxLayout* layout = nullptr;
	QScrollArea* attachmentsArea = nullptr;
	QPointer<QWidget> attachmentsHost;
	QVector<PendingAttachment> attachments;
	quint64 nextAttachmentId = 1;
	int minLines = 1;
	int maxLines = 8;
	int lastHeight = 0;
	int lastPreferredHeight = 0;
	ChatTheme theme;
	ChatFeatures features;
	FileMediaHandler fileMediaHandler;
	ClipboardImageHandler imageMediaHandler;
	StickerPacksLoader stickerLoader;

	void setupEditor();
	void applyTheme();
	void applyFeatures();
	void openMenu();
	void openContextMenu(const QPoint& globalPos);
	void applyHeight();
	void rebuildAttachments();
	bool addAttachmentSnippet(const QString& snippet, const QString& fileName,
		const QPixmap& preview, qint64 sizeBytes);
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
		"#ChatInputRoot { background:%1; border:1px solid %2; border-radius:%3px; }"
		"#ChatAttachmentItem { background:%4; border:1px solid %2; border-radius:6px; }"
		"#ChatAttachmentsArea QScrollBar:horizontal { background:transparent; height:6px; margin:2px 4px; }"
		"#ChatAttachmentsArea QScrollBar::handle:horizontal { background:%5; border-radius:3px; min-width:24px; }"
		"#ChatAttachmentsArea QScrollBar::add-line:horizontal, #ChatAttachmentsArea QScrollBar::sub-line:horizontal { width:0px; }"
		"#ChatAttachmentsArea QScrollBar::add-page:horizontal, #ChatAttachmentsArea QScrollBar::sub-page:horizontal { background:transparent; }")
		.arg(theme.inputBackground.name(), theme.inputBorder.name())
		.arg(theme.cornerRadius).arg(theme.otherBubble.name())
		.arg(theme.inputBorder.name()));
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

	d->rootLayout = new QVBoxLayout(this);
	d->rootLayout->setContentsMargins(6, 4, 6, 4);
	d->rootLayout->setSpacing(4);

	d->attachmentsArea = new QScrollArea(this);
	d->attachmentsArea->setObjectName(QStringLiteral("ChatAttachmentsArea"));
	d->attachmentsArea->setFrameShape(QFrame::NoFrame);
	d->attachmentsArea->setWidgetResizable(true);
	d->attachmentsArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	d->attachmentsArea->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	d->attachmentsArea->setStyleSheet(QStringLiteral(
		"QScrollArea#ChatAttachmentsArea { background:transparent; border:none; }"));
	d->attachmentsArea->viewport()->setAutoFillBackground(false);
	d->attachmentsArea->setFixedHeight(90);
	d->attachmentsArea->setVisible(false);
	d->rootLayout->addWidget(d->attachmentsArea);

	auto* inputRow = new QWidget(this);
	inputRow->setObjectName(QStringLiteral("ChatInputRow"));
	d->layout = new QHBoxLayout(inputRow);
	d->layout->setContentsMargins(0, 0, 0, 0);
	d->layout->setSpacing(4);
	d->rootLayout->addWidget(inputRow);

	// Кнопка с меню вверх: медиа, эмодзи/стикеры, вставка, внешний редактор.
	d->menuButton = new GlyphToolButton(QStringLiteral("＋"),
		QStringLiteral("Ещё"), inputRow, "ChatInputMenuButton");
	d->menuButton->setPopupMode(QToolButton::InstantPopup);
	d->layout->addWidget(d->menuButton, 0, Qt::AlignBottom);

	d->emojiButton = new GlyphToolButton(QStringLiteral("😊"),
		QStringLiteral("Эмодзи и стикеры"), inputRow, "ChatInputEmojiButton");
	d->emojiButton->setObjectName(QStringLiteral("ChatInputEmojiButton"));
	d->layout->addWidget(d->emojiButton, 0, Qt::AlignBottom);

	auto* editor = new ChatInputEditor(inputRow);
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
		QStringLiteral("Отправить (Enter)"), inputRow, "ChatInputSendButton");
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
	if ((body.isEmpty() && attachments.isEmpty()) || editor->isReadOnly()) {
		return;
	}

	QStringList parts;
	if (!body.isEmpty()) {
		parts.append(body);
	}
	for (const auto& item : attachments) {
		parts.append(item.markdown);
	}
	emit q->submitRequested(parts.join(QStringLiteral("\n\n")));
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
	if (mime->hasUrls()) {
		for (const auto& url : mime->urls()) {
			if (url.isLocalFile()
				&& QFileInfo(url.toLocalFile()).isFile()) {
				return true;
			}
		}
	}
	return mime->hasImage() && imageMediaHandler != nullptr;
}

bool ChatInput::Private::handleDropMime(const QMimeData* mime) {
	if (!mime || !canDropMime(mime)) {
		return false;
	}
	if (mime->hasUrls()) {
		QStringList paths;
		for (const auto& url : mime->urls()) {
			if (url.isLocalFile() && QFileInfo(url.toLocalFile()).isFile()) {
				paths.append(url.toLocalFile());
			}
		}
		if (!paths.isEmpty()) {
			return q->addFileAttachments(paths) > 0;
		}
	}
	if (mime->hasImage() && imageMediaHandler && !q->isReadOnly()) {
		QImage image = qvariant_cast<QImage>(mime->imageData());
		if (image.isNull() && QGuiApplication::clipboard()) {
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
			return addAttachmentSnippet(snippet, QStringLiteral("изображение.png"),
				QPixmap::fromImage(image), 0);
		}
	}
	return false;
}

void ChatInput::Private::openMenu() {
	QMenu menu(q);
	menu.setObjectName(QStringLiteral("ChatInputPlusMenu"));

	bool hasPreviousGroup = false;
	if (features.attachments) {
		QAction* imageAction = menu.addAction(QStringLiteral("Изображение…"));
		imageAction->setObjectName(QStringLiteral("ChatMenuInsertImage"));
		QObject::connect(imageAction, &QAction::triggered, q, [this] {
			const QStringList paths = QFileDialog::getOpenFileNames(q,
				QStringLiteral("Выберите изображения"), QString(),
				QStringLiteral("Изображения (*.png *.jpg *.jpeg *.bmp *.gif *.webp *.svg)"));
			for (const auto& path : paths) {
				q->insertFileMedia(path);
			}
		});
		QAction* videoAction = menu.addAction(QStringLiteral("Видео…"));
		videoAction->setObjectName(QStringLiteral("ChatMenuInsertVideo"));
		QObject::connect(videoAction, &QAction::triggered, q, [this] {
			const QStringList paths = QFileDialog::getOpenFileNames(q,
				QStringLiteral("Выберите видео"), QString(),
				QStringLiteral("Видео (*.mp4 *.m4v *.webm *.mkv *.avi *.mov *.wmv)"));
			for (const auto& path : paths) {
				q->insertFileMedia(path);
			}
		});
		QAction* fileAction = menu.addAction(QStringLiteral("Файл…"));
		fileAction->setObjectName(QStringLiteral("ChatMenuAddFile"));
		QObject::connect(fileAction, &QAction::triggered, q, [this] {
			const QStringList paths = QFileDialog::getOpenFileNames(q,
				QStringLiteral("Выберите файлы"));
			for (const auto& path : paths) {
				q->insertFileMedia(path);
			}
		});
		hasPreviousGroup = true;
	}
	if (features.stickers || features.emoji) {
		if (hasPreviousGroup) {
			menu.addSeparator();
		}
		QAction* emojiAction = menu.addAction(features.stickers
			? QStringLiteral("Эмодзи и стикеры") : QStringLiteral("Эмодзи"));
		emojiAction->setObjectName(QStringLiteral("ChatMenuEmojiSticker"));
		QObject::connect(emojiAction, &QAction::triggered, q, [this] {
			q->openEmojiStickerPicker();
		});
		hasPreviousGroup = true;
	}
	if (hasPreviousGroup) {
		menu.addSeparator();
	}
	QAction* pasteAction = menu.addAction(QStringLiteral("Вставить"));
	pasteAction->setObjectName(QStringLiteral("ChatMenuPaste"));
	pasteAction->setEnabled(!q->isReadOnly() && q->canPasteFromClipboard());
	QObject::connect(pasteAction, &QAction::triggered, q, [this] {
		q->pasteFromClipboard();
	});
	if (features.externalEditor) {
		menu.addSeparator();
		QAction* edit = menu.addAction(QStringLiteral("Редактировать"));
		edit->setObjectName(QStringLiteral("ChatMenuExternalEdit"));
		edit->setEnabled(true);
		QObject::connect(edit, &QAction::triggered, q, [this] {
			if (features.externalEditor) {
				emit q->editRequested(editor->text());
			}
		});
	}
	QAction* clear = menu.addAction(QStringLiteral("Очистить"));
	clear->setObjectName(QStringLiteral("ChatMenuClear"));
	clear->setEnabled(!editor->text().isEmpty() || !attachments.isEmpty());
	QObject::connect(clear, &QAction::triggered, q, [this] {
		q->clear();
	});

	const QPoint anchor = menuButton->mapToGlobal(QPoint(0, 0));
	const int menuHeight = menu.sizeHint().height();
	const QPoint position(anchor.x(), anchor.y() - menuHeight);
	menu.exec(position);
}

void ChatInput::Private::applyFeatures() {
	if (emojiButton) {
		emojiButton->setVisible(features.stickers || features.emoji);
		emojiButton->setEnabled(!q->isReadOnly());
		emojiButton->setToolTip(features.stickers
			? QStringLiteral("Эмодзи и стикеры") : QStringLiteral("Эмодзи"));
	}
	if (menuButton) {
		menuButton->setEnabled(!q->isReadOnly());
	}
	if (!features.attachments) {
		q->updateGeometry();
	}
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
	const int preferred = q->preferredHeight();
	if (target != lastHeight || preferred != lastPreferredHeight) {
		lastHeight = target;
		lastPreferredHeight = preferred;
		q->updateGeometry();
		emit q->heightChanged(preferred);
	}
}

void ChatInput::Private::rebuildAttachments() {
	if (attachmentsHost) {
		QWidget* old = attachmentsHost.data();
		attachmentsHost = nullptr;
		if (attachmentsArea->widget() == old) {
			attachmentsArea->takeWidget();
		}
		old->setParent(nullptr);
		old->hide();
		old->deleteLater();
	}

	if (attachments.isEmpty()) {
		attachmentsArea->setVisible(false);
		applyHeight();
		return;
	}

	auto* host = new QWidget(attachmentsArea);
	host->setObjectName(QStringLiteral("ChatAttachmentsHost"));
	host->setAutoFillBackground(false);
	host->setStyleSheet(QStringLiteral("background:transparent;"));
	auto* hostLayout = new QHBoxLayout(host);
	hostLayout->setContentsMargins(2, 0, 2, 2);
	hostLayout->setSpacing(8);
	hostLayout->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);

	const Feed::Theme feedTheme = theme.feedTheme();
	for (const auto& item : attachments) {
		auto* chip = new QFrame(host);
		chip->setObjectName(QStringLiteral("ChatAttachmentItem"));
		chip->setProperty("attachmentId", QVariant::fromValue(item.id));
		chip->setProperty("fileName", item.fileName);
		chip->setFixedSize(232, 68);
		auto* chipLayout = new QHBoxLayout(chip);
		chipLayout->setContentsMargins(6, 6, 6, 6);
		chipLayout->setSpacing(8);

		auto* preview = new QLabel(chip);
		preview->setObjectName(QStringLiteral("ChatAttachmentPreview"));
		preview->setFixedSize(48, 48);
		preview->setAlignment(Qt::AlignCenter);
		preview->setStyleSheet(QStringLiteral("border:none; background:transparent;"));
		if (!item.preview.isNull()) {
			preview->setPixmap(item.preview.scaled(48, 48, Qt::KeepAspectRatio,
				Qt::SmoothTransformation));
		}
		else {
			preview->setText(QStringLiteral("📎"));
			QFont iconFont = preview->font();
			iconFont.setPointSize(iconFont.pointSize() + 8);
			preview->setFont(iconFont);
		}
		chipLayout->addWidget(preview, 0);

		auto* infoLayout = new QVBoxLayout();
		infoLayout->setContentsMargins(0, 0, 0, 0);
		infoLayout->setSpacing(2);
		auto* nameLabel = new QLabel(chip);
		nameLabel->setObjectName(QStringLiteral("ChatAttachmentName"));
		nameLabel->setText(nameLabel->fontMetrics().elidedText(item.fileName,
			Qt::ElideMiddle, 124));
		nameLabel->setToolTip(item.fileName);
		nameLabel->setStyleSheet(QStringLiteral("border:none; color:%1;")
			.arg(feedTheme.text.name()));
		infoLayout->addWidget(nameLabel);

		QString details = formatAttachmentSize(item.sizeBytes);
		if (details.isEmpty()) {
			const QString suffix = QFileInfo(item.fileName).suffix();
			details = suffix.isEmpty() ? QStringLiteral("Вложение")
				: suffix.toUpper();
		}
		auto* sizeLabel = new QLabel(details, chip);
		sizeLabel->setObjectName(QStringLiteral("ChatAttachmentSize"));
		sizeLabel->setStyleSheet(QStringLiteral("border:none; color:%1;")
			.arg(feedTheme.mutedText.name()));
		infoLayout->addWidget(sizeLabel);
		chipLayout->addLayout(infoLayout, 1);

		auto* remove = new QToolButton(chip);
		remove->setObjectName(QStringLiteral("ChatAttachmentRemoveButton"));
		remove->setProperty("attachmentId", QVariant::fromValue(item.id));
		remove->setText(QStringLiteral("✕"));
		remove->setToolTip(QStringLiteral("Удалить вложение"));
		remove->setFixedSize(24, 24);
		remove->setFocusPolicy(Qt::NoFocus);
		remove->setCursor(Qt::PointingHandCursor);
		remove->setEnabled(!editor->isReadOnly());
		const quint64 id = item.id;
		QObject::connect(remove, &QToolButton::clicked, q, [this, id] {
			q->removeAttachment(id);
		});
		chipLayout->addWidget(remove, 0, Qt::AlignTop);
		hostLayout->addWidget(chip, 0);
	}
	hostLayout->addStretch(1);
	attachmentsHost = host;
	attachmentsArea->setWidget(host);
	attachmentsArea->setVisible(true);
	applyHeight();
}

bool ChatInput::Private::addAttachmentSnippet(const QString& snippet,
	const QString& fileName, const QPixmap& preview, qint64 sizeBytes) {
	const QString block = snippet.trimmed();
	if (editor->isReadOnly() || block.isEmpty()) {
		return false;
	}

	QString name = fileName.trimmed();
	if (name.isEmpty()) {
		static const QRegularExpression blockNamePattern(
			QStringLiteral("^!(?:video|file)?\\[([^\\]]*)\\]"));
		const auto match = blockNamePattern.match(block);
		name = match.hasMatch() ? match.captured(1).trimmed() : QString();
	}
	if (name.isEmpty()) {
		name = QStringLiteral("Вложение");
	}

	PendingAttachment item;
	item.id = nextAttachmentId++;
	item.fileName = name;
	item.markdown = block;
	item.preview = preview;
	item.sizeBytes = sizeBytes;
	attachments.append(item);
	rebuildAttachments();
	emit q->attachmentsChanged();
	return true;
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
	if (!d->attachments.isEmpty()) {
		d->attachments.clear();
		d->rebuildAttachments();
		emit attachmentsChanged();
	}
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
	for (auto* button : findChildren<QToolButton*>()) {
		if (button->objectName() == QLatin1String("ChatAttachmentRemoveButton")) {
			button->setEnabled(!readOnly);
		}
	}
}

bool ChatInput::isReadOnly() const {
	return d->editor->isReadOnly();
}

void ChatInput::setTheme(const ChatTheme& theme) {
	d->theme = theme;
	d->applyTheme();
	if (!d->attachments.isEmpty()) {
		d->rebuildAttachments();
	}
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
	const int rowHeight = qMax(d->editor->height(),
		qMax(d->menuButton->sizeHint().height(), d->sendButton->sizeHint().height()));
	int height = rowHeight + d->rootLayout->contentsMargins().top()
		+ d->rootLayout->contentsMargins().bottom();
	if (!d->attachments.isEmpty()) {
		height += d->attachmentsArea->height() + d->rootLayout->spacing();
	}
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

void ChatInput::setFeatures(const ChatFeatures& features) {
	d->features = features;
	d->applyFeatures();
}

ChatFeatures ChatInput::features() const {
	return d->features;
}

bool ChatInput::insertFileMedia(const QString& filePath) {
	if (!d->features.attachments) {
		return false;
	}
	const QFileInfo info(filePath);
	if (isReadOnly() || filePath.trimmed().isEmpty()) {
		return false;
	}
	QPixmap preview;
	if (isImageSuffix(filePath)) {
		preview.load(filePath);
	}
	if (!d->fileMediaHandler) {
		return d->addAttachmentSnippet(localFileMarkdown(filePath),
			info.fileName(), preview, info.size());
	}
	QString error;
	const QString snippet = d->fileMediaHandler(filePath, &error);
	if (snippet.isEmpty()) {
		emit mediaError(error.isEmpty()
			? QStringLiteral("Не удалось добавить файл: %1").arg(filePath)
			: error);
		return false;
	}
	return d->addAttachmentSnippet(snippet, info.fileName(), preview, info.size());
}

int ChatInput::addFileAttachments(const QStringList& filePaths) {
	if (!d->features.attachments) {
		return 0;
	}
	int added = 0;
	for (const auto& path : filePaths) {
		if (insertFileMedia(path)) {
			added++;
		}
	}
	return added;
}

void ChatInput::insertMediaMarkdown(const QString& snippet) {
	if (!d->features.attachments) {
		return;
	}
	d->addAttachmentSnippet(snippet, QString(), QPixmap(), 0);
}

bool ChatInput::removeAttachment(quint64 attachmentId) {
	if (isReadOnly()) {
		return false;
	}
	for (int i = 0; i < d->attachments.size(); i++) {
		if (d->attachments.at(i).id == attachmentId) {
			d->attachments.removeAt(i);
			d->rebuildAttachments();
			emit attachmentsChanged();
			return true;
		}
	}
	return false;
}

int ChatInput::attachmentCount() const {
	return d->attachments.size();
}

QStringList ChatInput::attachmentFileNames() const {
	QStringList names;
	names.reserve(d->attachments.size());
	for (const auto& item : d->attachments) {
		names.append(item.fileName);
	}
	return names;
}

void ChatInput::showContextMenu(const QPoint& globalPos) {
	d->openContextMenu(globalPos);
}

bool ChatInput::canDropMedia(const QMimeData* mime) const {
	if (isReadOnly() || !d->features.attachments) {
		return false;
	}
	return d->canDropMime(mime);
}

bool ChatInput::dropMedia(const QMimeData* mime) {
	if (isReadOnly() || !d->features.attachments) {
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
	if (!d->features.attachments) {
		return !clipboard->text().isEmpty();
	}
	if (mime->hasImage() && d->imageMediaHandler) {
		return true;
	}
	if (mime->hasUrls()) {
		for (const auto& url : mime->urls()) {
			if (url.isLocalFile() && QFileInfo(url.toLocalFile()).isFile()) {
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

	if (!d->features.attachments) {
		if (!clipboard->text().isEmpty()) {
			d->editor->insertText(clipboard->text());
			d->applyHeight();
			return true;
		}
		return false;
	}

	// Локальные файлы из проводника важнее сгенерированного превью hasImage:
	// так сохраняются исходное имя файла и его формат.
	if (mime && mime->hasUrls()) {
		bool inserted = false;
		for (const auto& url : mime->urls()) {
			if (url.isLocalFile() && QFileInfo(url.toLocalFile()).isFile()
				&& insertFileMedia(url.toLocalFile())) {
				inserted = true;
			}
		}
		if (inserted) {
			return true;
		}
	}

	// У браузеров и скриншотов локального файла нет — берём саму картинку.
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
			return d->addAttachmentSnippet(snippet,
				QStringLiteral("изображение.png"), QPixmap::fromImage(image), 0);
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
	if (isReadOnly() || (!d->features.stickers && !d->features.emoji)) {
		return;
	}
	auto* picker = new QDialog(this, Qt::Popup | Qt::FramelessWindowHint);
	picker->setObjectName(QStringLiteral("ChatEmojiStickerPicker"));
	picker->setAttribute(Qt::WA_DeleteOnClose, true);
	picker->setModal(false);
	picker->setWindowTitle(d->features.stickers && d->features.emoji
		? QStringLiteral("Эмодзи и стикеры")
		: d->features.emoji ? QStringLiteral("Эмодзи") : QStringLiteral("Стикеры"));

	auto* outer = new QVBoxLayout(picker);
	outer->setContentsMargins(8, 8, 8, 8);
	outer->setSpacing(6);
	auto* tabs = new QTabWidget(picker);
	outer->addWidget(tabs);

	if (d->features.emoji) {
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
	}

	if (d->features.stickers) {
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
	}

	const QSize hint = picker->sizeHint();
	const int pickerWidth = qBound(360, hint.width(), 480);
	const int pickerHeight = qBound(340, hint.height(), 460);
	picker->resize(pickerWidth, pickerHeight);
	const QPoint anchor = mapToGlobal(QPoint(0, 0));
	picker->move(qMax(0, anchor.x()), qMax(0, anchor.y() - pickerHeight - 6));
	picker->show();
}
