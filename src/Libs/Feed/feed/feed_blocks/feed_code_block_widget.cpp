#include "Libs/Feed/feed/feed_blocks/feed_code_block_widget.h"

#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"
#include "Libs/BaseWidgets/editor/widgets/paged_text_editor.h"

#include <QResizeEvent>

namespace Feed {

CodeBlockWidget::CodeBlockWidget(const Markdown::Block& block,
	const Markdown::CodeBlock& content, const BlockContext& context,
	QWidget* parent)
	: BlockWidget(block, context, parent)
	, content(content) {
	textEditor = new PagedTextEditor(this);
	textEditor->setObjectName(QStringLiteral("FeedCodeEditor"));
	// Просмотр: текст нельзя править, перенос включён, номера строк видны,
	// подсветка блока и строки курсора не нужны — курсора здесь нет.
	textEditor->setReadOnly(true);
	textEditor->setWordWrap(true);
	textEditor->setLineNumbersVisible(true);
	textEditor->setBlockHighlightEnabled(false);
	textEditor->setCursorLineHighlightEnabled(false);
	textEditor->setFoldingEnabled(false);
	textEditor->setFrameShape(QFrame::NoFrame);
	textEditor->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	textEditor->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	textEditor->setContentMargins(QMargins(6, 4, 6, 4));
	if (context.theme.codeFont.pointSize() > 0) {
		textEditor->setFontSize(context.theme.codeFont.pointSize());
	}
	textEditor->setLanguageService(context.languages);
	if (auto* language = resolveLanguage()) {
		textEditor->setHighlightingLanguage(language);
	}
	textEditor->setText(content.text);

	// Выделение ведёт карточка, как и для остальных блоков: редактор только
	// отдаёт позиции и рисует подсветку. Своя мышь и автопрокрутка ему не
	// нужны — иначе протяжка за край блока крутила бы скрытую полосу.
	textEditor->setMouseSelectionEnabled(false);
	textEditor->setSelectionAutoScrollEnabled(false);
	textEditor->setCursorPosition(0, 0);

	// Заморозка: код в карточке — часть раскладки ленты, а не отдельный
	// редактор. Размер шрифта задаёт тема (выше), и жест ему больше не
	// меняет: Ctrl+колесо над кодом не увеличивает текст, а прокручивает
	// ленту вместе с остальным содержимым. Иначе блок «уезжал» бы под
	// курсором и переразложил бы карточку.
	textEditor->setFrozen(true);

	// Новый документ индексируется асинхронно: до готовности редактор знает
	// только высоту в одну строку. Когда индексация и число строк меняются,
	// высота блока считается заново — иначе карточка обрежет код.
	connect(textEditor, &PagedTextEditor::indexingFinished, this,
		[this](bool) { notifyHeightChanged(); });
	connect(textEditor, &PagedTextEditor::lineCountChanged, this,
		[this](int) { notifyHeightChanged(); });
	connect(textEditor, &PagedTextEditor::wordWrapChanged, this,
		[this](bool) { notifyHeightChanged(); });
}

int CodeBlockWidget::heightForWidth(int width) const {
	// Высоту знает сам редактор: он один считает раскладку строк с переносом.
	return textEditor->contentHeightForWidth(qMax(1, width)) + 2 * kBlockMargin;
}

PagedTextEditor* CodeBlockWidget::editor() const {
	return textEditor;
}

QVector<QWidget*> CodeBlockWidget::pointerTargets() const {
	// Мышь приходит в область текста редактора: событие идёт через его
	// `viewport`, а сам редактор мышиное выделение уже не берёт.
	return { textEditor->viewport() };
}

bool CodeBlockWidget::hasSelectableText() const {
	return !content.text.isEmpty();
}

QString CodeBlockWidget::selectableText() const {
	// Строки разделены '\n' — так же, как их отдаёт `PagedTextEditor::text()`
	// и как они стыкуются с соседними блоками карточки.
	return content.text;
}

int CodeBlockWidget::positionAt(const QPoint& point) const {
	// Редактор стоит в блоке со сдвигом на отступ, а карточка передаёт точку
	// в координатах блока: переводим в координаты области просмотра.
	const QPoint local = point - QPoint(0, kBlockMargin)
		- textEditor->geometry().topLeft();
	return textEditor->offsetAt(local);
}

QString CodeBlockWidget::selectedText(int from, int to) const {
	const QString text = content.text;
	from = qBound(0, from, text.size());
	to = qBound(0, to, text.size());
	if (from >= to) {
		return QString();
	}

	// Кусок кода уходит в буфер в ограждении markdown: без него вставка
	// потеряла бы язык и превратилась бы в обычный текст. Ограждение
	// добавляется только к непустому куску.
	const QString part = text.mid(from, to - from);
	return QStringLiteral("```%1\n%2\n```").arg(content.language, part);
}

void CodeBlockWidget::setSelectionRange(int from, int to) {
	// Подсветку рисует редактор сам: он знает раскладку с переносом строк.
	textEditor->setSelectionOffsets(from, to);
}

void CodeBlockWidget::resizeEvent(QResizeEvent* event) {
	BlockWidget::resizeEvent(event);
	const int height = heightForWidth(width());
	textEditor->setGeometry(0, kBlockMargin, width(),
		qMax(1, height - 2 * kBlockMargin));
}

const HighlightLanguage* CodeBlockWidget::resolveLanguage() const {
	const BlockContext& ctx = context();
	if (!ctx.languages || content.language.isEmpty()) {
		return nullptr;
	}

	// Язык ограждения — это идентификатор, mime-тип или расширение файла.
	const QString id = content.language.trimmed().toLower();
	if (const auto* language = ctx.languages->language(id)) {
		return language;
	}
	if (const auto* language = ctx.languages->languageForMimeType(id)) {
		return language;
	}
	return ctx.languages->languageForExtension(id);
}

} // namespace Feed
