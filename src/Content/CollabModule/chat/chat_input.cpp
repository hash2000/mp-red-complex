#include "Content/CollabModule/chat/chat_input.h"

#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"
#include "Libs/BaseWidgets/widgets/glyph_tool_button.h"

#include <QAction>
#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMenu>

namespace {

/// Клавиша отправки: Enter без модификаторов отправляет сообщение.
///
/// Shift+Enter и Ctrl+Enter остаются редактору — он переносит строку. Сам
/// редактор отправкой не занимается: в чате Enter означает «отправить», и
/// решает это строка ввода, а не общий редактор.
bool isSendKey(const QKeyEvent* event) {
	if (event->key() != Qt::Key_Return && event->key() != Qt::Key_Enter) {
		return false;
	}

	return (event->modifiers()
		& (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier)) == 0;
}

} // namespace

class ChatInput::Private {
public:
	ChatInput* q = nullptr;
	PagedTextEditor* editor = nullptr;
	GlyphToolButton* menuButton = nullptr;
	GlyphToolButton* sendButton = nullptr;
	QHBoxLayout* layout = nullptr;
	int minLines = 1;
	int maxLines = 8;
	int lastHeight = 0;
	ChatTheme theme;

	void setupEditor();
	void applyTheme();
	void openMenu();
	void applyHeight();
	int lineHeight() const;
	void submit();
};

void ChatInput::Private::setupEditor() {
	editor->setObjectName(QStringLiteral("ChatInputEditor"));
	// Ввод сообщения: markdown с переносом строк, но без служебной мишуры
	// редактора — номеров строк и подсветки текущего блока.
	editor->setWordWrap(true);
	editor->setLineNumbersVisible(false);
	editor->setBlockHighlightEnabled(false);
	editor->setCursorLineHighlightEnabled(false);
	editor->setFoldingEnabled(false);
	editor->setTabWidth(2);
	editor->setPlaceholderText(QStringLiteral("Сообщение…"));
	editor->setFrameShape(QFrame::NoFrame);
	// Редактор не прокручивается сам: высоту задаёт внешняя раскладка, а
	// прокрутка появляется только на пределе `maxLines`.
	editor->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	editor->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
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

	// Кнопка с меню вверх: обычное сообщение пишут здесь, длинное — в
	// отдельном документе редактора.
	d->menuButton = new GlyphToolButton(QStringLiteral("＋"),
		QStringLiteral("Ещё"), this, "ChatInputMenuButton");
	d->menuButton->setPopupMode(QToolButton::InstantPopup);
	d->layout->addWidget(d->menuButton, 0, Qt::AlignBottom);

	d->editor = new PagedTextEditor(this);
	d->setupEditor();
	// Enter в редакторе вставляет строку, а в чате он отправляет: строка
	// ввода перехватывает клавишу до редактора.
	d->editor->installEventFilter(this);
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

void ChatInput::Private::openMenu() {
	QMenu menu(q);

	// «Редактировать» открывает сообщение отдельным документом: длинный текст
	// удобнее писать в полноценном редакторе с номерами строк.
	QAction* edit = menu.addAction(QStringLiteral("Редактировать"));
	edit->setEnabled(true);
	menu.addSeparator();
	QAction* clear = menu.addAction(QStringLiteral("Очистить"));
	clear->setEnabled(!editor->text().isEmpty());

	// Меню открывается вверх: кнопка стоит у нижнего края окна.
	const QPoint anchor = menuButton->mapToGlobal(QPoint(0, 0));
	const int menuHeight = menu.sizeHint().height();
	const QPoint position(anchor.x(), anchor.y() - menuHeight);
	const QAction* chosen = menu.exec(position);
	if (chosen == edit) {
		emit q->editRequested(editor->text());
	}
	else if (chosen == clear) {
		editor->setText(QString());
	}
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

	// Ввод сообщения — markdown: подсветка подсказывает синтаксис, который
	// поймёт лента.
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

bool ChatInput::eventFilter(QObject* watched, QEvent* event) {
	if (watched != d->editor) {
		return QWidget::eventFilter(watched, event);
	}

	// Enter отправляет сообщение; остальные комбинации (Shift+Enter,
	// Ctrl+Enter) остаются редактору и переносят строку.
	if (event->type() == QEvent::KeyPress) {
		auto* key = static_cast<QKeyEvent*>(event);
		if (isSendKey(key)) {
			d->submit();
			return true;
		}
	}

	return QWidget::eventFilter(watched, event);
}
