#pragma once
#include "Libs/Feed/feed/feed_block_widget.h"

class HighlightLanguage;
class PagedTextEditor;

namespace Feed {

/// Блок кода: `PagedTextEditor` в режиме заморозки.
///
/// Перенос включён, линейка номеров строк тоже, подсветка блока и выделение
/// строки курсора выключены: это просмотр, а не правка. Собственной прокрутки
/// нет — высота блока равна высоте текста с отступами содержимого, а
/// прокручивается лента.
///
/// Выделение ведёт карточка, как и для остальных блоков: редактор только
/// отдаёт позиции и рисует подсветку. Поэтому мышиное выделение самого
/// редактора и его автопрокрутка выключены, а мышь слушает карточка.
class CodeBlockWidget final : public BlockWidget {
public:
	CodeBlockWidget(const Markdown::Block& block,
		const Markdown::CodeBlock& content, const BlockContext& context,
		QWidget* parent = nullptr);

	int heightForWidth(int width) const override;

	PagedTextEditor* editor() const;

	QVector<QWidget*> pointerTargets() const override;
	bool hasSelectableText() const override;
	QString selectableText() const override;
	int positionAt(const QPoint& point) const override;
	QString selectedText(int from, int to) const override;
	void setSelectionRange(int from, int to) override;

protected:
	void resizeEvent(QResizeEvent* event) override;

private:
	const HighlightLanguage* resolveLanguage() const;

	Markdown::CodeBlock content;
	PagedTextEditor* textEditor = nullptr;
};

} // namespace Feed
