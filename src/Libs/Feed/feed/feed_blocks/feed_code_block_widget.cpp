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
