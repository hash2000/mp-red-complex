#include "Libs/Feed/feed/feed_block_widget.h"

#include "Libs/Feed/feed/feed_blocks/feed_code_block_widget.h"
#include "Libs/Feed/feed/feed_blocks/feed_file_block_widget.h"
#include "Libs/Feed/feed/feed_blocks/feed_image_block_widget.h"
#include "Libs/Feed/feed/feed_blocks/feed_list_block_widget.h"
#include "Libs/Feed/feed/feed_blocks/feed_sticker_block_widget.h"
#include "Libs/Feed/feed/feed_blocks/feed_table_block_widget.h"
#include "Libs/Feed/feed/feed_blocks/feed_text_block_widget.h"
#include "Libs/Feed/feed/feed_blocks/feed_video_block_widget.h"

namespace Feed {

class BlockWidget::Private {
public:
	Markdown::Block block;
	BlockContext context;
};

BlockWidget::BlockWidget(const Markdown::Block& block,
	const BlockContext& context, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->block = block;
	d->context = context;

	setFocusPolicy(Qt::NoFocus);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

BlockWidget::~BlockWidget() = default;

const Markdown::Block& BlockWidget::block() const {
	return d->block;
}

const BlockContext& BlockWidget::context() const {
	return d->context;
}

bool BlockWidget::hasHeightForWidth() const {
	return true;
}

QVector<QWidget*> BlockWidget::pointerTargets() const {
	return {};
}

bool BlockWidget::acceptsPointerPress(const QPoint& point) const {
	Q_UNUSED(point);
	return true;
}

bool BlockWidget::hasSelectableText() const {
	return false;
}

QString BlockWidget::selectableText() const {
	return QString();
}

int BlockWidget::positionAt(const QPoint& point) const {
	Q_UNUSED(point);
	return 0;
}

QString BlockWidget::selectedText(int from, int to) const {
	Q_UNUSED(from);
	Q_UNUSED(to);
	return QString();
}

void BlockWidget::setSelectionRange(int from, int to) {
	Q_UNUSED(from);
	Q_UNUSED(to);
}

QSize BlockWidget::sizeHint() const {
	const int width = this->width() > 0 ? this->width() : 320;
	return QSize(320, heightForWidth(width));
}

void BlockWidget::notifyHeightChanged() {
	updateGeometry();
	emit contentHeightChanged();
}

BlockWidget* createBlockWidget(const Markdown::Block& block,
	const BlockContext& context, QWidget* parent) {
	// Тип блока выбирается по содержимому: разбор markdown уже решил, что
	// здесь текст, код, таблица, картинка или список.
	if (const auto* text = std::get_if<Markdown::TextBlock>(&block.content)) {
		return new TextBlockWidget(block, *text, context, parent);
	}
	if (const auto* code = std::get_if<Markdown::CodeBlock>(&block.content)) {
		return new CodeBlockWidget(block, *code, context, parent);
	}
	if (const auto* table = std::get_if<Markdown::TableBlock>(&block.content)) {
		return new TableBlockWidget(block, *table, context, parent);
	}
	if (const auto* image = std::get_if<Markdown::ImageBlock>(&block.content)) {
		return new ImageBlockWidget(block, *image, context, parent);
	}
	if (const auto* video = std::get_if<Markdown::VideoBlock>(&block.content)) {
		return new VideoBlockWidget(block, *video, context, parent);
	}
	if (const auto* file = std::get_if<Markdown::FileBlock>(&block.content)) {
		return new FileBlockWidget(block, *file, context, parent);
	}
	if (const auto* sticker = std::get_if<Markdown::StickerBlock>(&block.content)) {
		return new StickerBlockWidget(block, *sticker, context, parent);
	}
	if (const auto* list = std::get_if<Markdown::ListBlock>(&block.content)) {
		return new ListBlockWidget(block, *list, context, parent);
	}

	return nullptr;
}

} // namespace Feed
