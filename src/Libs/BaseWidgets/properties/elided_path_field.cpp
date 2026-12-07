#include "Libs/BaseWidgets/properties/elided_path_field.h"

#include <QClipboard>
#include <QEvent>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QResizeEvent>
#include <QStringList>
#include <QToolButton>

namespace {

/// Сторона квадратной кнопки копирования.
constexpr int kCopyButtonSize = 22;

} // namespace

ElidedPathField::ElidedPathField(QWidget* parent)
	: QWidget(parent)
	, _placeholderText(QStringLiteral("—")) {
	setObjectName(QStringLiteral("ElidedPathField"));
	// Поле не диктует ширину строки свойств: длинный текст сокращается,
	// а не растягивает панель.
	setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	setMinimumWidth(0);

	auto* layout = new QHBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(4);

	_label = new QLabel(this);
	_label->setObjectName(QStringLiteral("ElidedPathFieldLabel"));
	// Значение — обычный текст: путь или адрес может содержать символы
	// разметки, которые не должны трактоваться как rich text.
	_label->setTextFormat(Qt::PlainText);
	_label->setWordWrap(false);
	_label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	_label->setMinimumWidth(0);
	// Ширина метки известна только после раскладки: эллипсис пересчитывается
	// по её собственному resizeEvent.
	_label->installEventFilter(this);

	_copyButton = new QToolButton(this);
	_copyButton->setObjectName(QStringLiteral("ElidedPathFieldCopy"));
	_copyButton->setText(QStringLiteral("⧉"));
	_copyButton->setToolTip(tr("Копировать"));
	_copyButton->setAutoRaise(true);
	_copyButton->setCursor(Qt::PointingHandCursor);
	_copyButton->setFocusPolicy(Qt::NoFocus);
	_copyButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
	_copyButton->setFixedSize(kCopyButtonSize, kCopyButtonSize);
	// Общий стиль QToolButton задаёт заметные отступы, из-за которых глиф
	// обрезается в квадратной кнопке.
	_copyButton->setStyleSheet(QStringLiteral("padding: 0px;"));
	_copyButton->setEnabled(false);
	connect(_copyButton, &QToolButton::clicked, this, &ElidedPathField::copyToClipboard);

	layout->addWidget(_label, 1);
	layout->addWidget(_copyButton);

	updateElidedText();
	updateToolTip();
}

ElidedPathField::~ElidedPathField() = default;

QString ElidedPathField::text() const {
	return _text;
}

void ElidedPathField::setText(const QString& text) {
	if (_text == text) {
		return;
	}

	_text = text;
	_copyButton->setEnabled(!_text.isEmpty());
	updateToolTip();
	updateElidedText();
}

QString ElidedPathField::placeholderText() const {
	return _placeholderText;
}

void ElidedPathField::setPlaceholderText(const QString& placeholder) {
	if (_placeholderText == placeholder) {
		return;
	}

	_placeholderText = placeholder;
	updateElidedText();
}

QString ElidedPathField::hint() const {
	return _hint;
}

void ElidedPathField::setHint(const QString& hint) {
	if (_hint == hint) {
		return;
	}

	_hint = hint;
	updateToolTip();
}

QLabel* ElidedPathField::label() const {
	return _label;
}

QToolButton* ElidedPathField::copyButton() const {
	return _copyButton;
}

void ElidedPathField::setCopyButtonVisible(bool visible) {
	_copyButton->setVisible(visible);
}

void ElidedPathField::resizeEvent(QResizeEvent* event) {
	QWidget::resizeEvent(event);
	updateElidedText();
}

bool ElidedPathField::eventFilter(QObject* watched, QEvent* event) {
	if (watched == _label && event->type() == QEvent::Resize) {
		updateElidedText();
	}

	return QWidget::eventFilter(watched, event);
}

void ElidedPathField::updateElidedText() {
	if (!_label) {
		return;
	}

	const QString shown = _text.isEmpty() ? _placeholderText : _text;

	// До первой раскладки ширина неизвестна: показываем полный текст, эллипсис
	// пересчитает resizeEvent метки.
	const int available = _label->contentsRect().width();
	if (available <= 0) {
		_label->setText(shown);
		return;
	}

	_label->setText(_label->fontMetrics().elidedText(shown, Qt::ElideMiddle, available));
}

void ElidedPathField::updateToolTip() {
	if (!_label) {
		return;
	}

	// Полный текст всегда доступен в подсказке: на экране он сокращён.
	QStringList parts;
	if (!_hint.isEmpty()) {
		parts.append(_hint);
	}
	if (!_text.isEmpty()) {
		parts.append(_text);
	}

	_label->setToolTip(parts.join(QLatin1Char('\n')));
}

void ElidedPathField::copyToClipboard() {
	if (_text.isEmpty()) {
		return;
	}

	auto* clipboard = QGuiApplication::clipboard();
	if (!clipboard) {
		return;
	}

	// Копируется полный путь, без сокращений.
	clipboard->setText(_text);
	emit textCopied(_text);
}
