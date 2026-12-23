#include "Libs/BaseWidgets/formatted_list/formatted_block_widget.h"

#include <QHBoxLayout>
#include <QResizeEvent>
#include <QVBoxLayout>

class FormattedBlockWidget::Private {
public:
	FormattedBlockWidget* q = nullptr;
	FormattedBlocks::Block block;
	FormattedBlockContext context;
	QVBoxLayout* layout = nullptr;
	QWidget* content = nullptr;
};

FormattedBlockWidget::FormattedBlockWidget(const FormattedBlocks::Block& block,
	const FormattedBlockContext& context, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	d->block = block;
	d->context = context;

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	d->layout = layout;

	setFocusPolicy(Qt::NoFocus);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

FormattedBlockWidget::~FormattedBlockWidget() = default;

const FormattedBlocks::Block& FormattedBlockWidget::block() const {
	return d->block;
}

const FormattedBlockContext& FormattedBlockWidget::context() const {
	return d->context;
}

int FormattedBlockWidget::heightForWidth(int width) const {
	if (const QWidget* content = d->content) {
		return content->heightForWidth(qMax(1, width));
	}

	return qMax(1, fontMetrics().height());
}

bool FormattedBlockWidget::hasHeightForWidth() const {
	return true;
}

QSize FormattedBlockWidget::sizeHint() const {
	const int height = heightForWidth(width() > 0 ? width() : 320);
	return QSize(320, height);
}

void FormattedBlockWidget::setContentWidget(QWidget* widget) {
	if (!widget || !d->layout) {
		return;
	}

	d->content = widget;
	d->layout->addWidget(widget);
}

void FormattedBlockWidget::emitContentHeightChanged() {
	// Блок занимает всю ширину: высота изменилась, значит содержимое стало
	// выше или ниже при той же ширине.
	updateGeometry();
	emit contentHeightChanged();
}

QWidget* FormattedBlockWidget::contentWidget() const {
	return d->content;
}

void FormattedBlockWidget::resizeEvent(QResizeEvent* event) {
	QWidget::resizeEvent(event);
	if (d->content) {
		// Блок растянулся: число экранных строк могло измениться, поэтому
		// содержимое получает шанс пересчитать свою высоту.
		d->content->updateGeometry();
	}
}
