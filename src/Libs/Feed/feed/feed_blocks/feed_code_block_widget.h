#pragma once
#include "Libs/Feed/feed/feed_block_widget.h"

class HighlightLanguage;
class PagedTextEditor;

namespace Feed {

/// Блок кода: `PagedTextEditor` в режиме только чтения.
///
/// Перенос включён, линейка номеров строк тоже, подсветка блока и выделение
/// строки курсора выключены: это просмотр, а не правка. Собственная прокрутка
/// выключена — высота блока равна высоте текста, а прокручивается лента.
class CodeBlockWidget final : public BlockWidget {
public:
	CodeBlockWidget(const Markdown::Block& block,
		const Markdown::CodeBlock& content, const BlockContext& context,
		QWidget* parent = nullptr);

	int heightForWidth(int width) const override;

	PagedTextEditor* editor() const;

protected:
	void resizeEvent(QResizeEvent* event) override;

private:
	const HighlightLanguage* resolveLanguage() const;

	Markdown::CodeBlock content;
	PagedTextEditor* textEditor = nullptr;
};

} // namespace Feed
