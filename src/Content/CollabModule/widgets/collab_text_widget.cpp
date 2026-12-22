#include "Content/CollabModule/widgets/collab_text_widget.h"
#include "Content/CollabModule/services/collab_service.h"
#include "Libs/Collab/text_replica.h"

#include <QTextCursor>

struct CollabTextWidget::Private {
	CollabService* service = nullptr;
	bool applying = false;
};

CollabTextWidget::CollabTextWidget(CollabService* service, QWidget* parent)
	: QPlainTextEdit(parent)
	, d(std::make_unique<Private>()) {
	d->service = service;
	setPlaceholderText(QStringLiteral("Совместный текст: изменения уходят пирам…"));

	if (d->service && d->service->text()) {
		setPlainText(d->service->text()->text());
	}

	connect(this, &QPlainTextEdit::textChanged, this, &CollabTextWidget::onTextEdited);
	connect(this, &QPlainTextEdit::cursorPositionChanged, this,
		&CollabTextWidget::onCursorMoved);

	if (d->service) {
		connect(d->service, &CollabService::textChanged, this,
			&CollabTextWidget::refreshFromModel);
	}
}

CollabService* CollabTextWidget::service() const {
	return d->service;
}

CollabTextWidget::~CollabTextWidget() = default;

void CollabTextWidget::refreshFromModel() {
	if (!d->service || !d->service->text() || d->applying) {
		return;
	}

	const auto modelText = d->service->text()->text();
	if (toPlainText() == modelText) {
		return;
	}

	const int cursor = textCursor().position();
	d->applying = true;
	setPlainText(modelText);

	auto newCursor = textCursor();
	newCursor.setPosition(qBound(0, cursor, modelText.size()));
	setTextCursor(newCursor);
	d->applying = false;
}

void CollabTextWidget::onTextEdited() {
	if (d->applying || !d->service || !d->service->text()) {
		return;
	}

	const auto oldText = d->service->text()->text();
	const auto newText = toPlainText();
	if (oldText == newText) {
		return;
	}

	applyDiff(oldText, newText);
}

void CollabTextWidget::onCursorMoved() {
	if (d->applying || !d->service) {
		return;
	}
	d->service->updatePresence(textCursor().position());
}

void CollabTextWidget::applyDiff(const QString& oldText, const QString& newText) {
	int prefix = 0;
	while (prefix < oldText.size() && prefix < newText.size()
		&& oldText.at(prefix) == newText.at(prefix)) {
		prefix++;
	}

	int suffix = 0;
	while (suffix < oldText.size() - prefix && suffix < newText.size() - prefix
		&& oldText.at(oldText.size() - 1 - suffix)
			== newText.at(newText.size() - 1 - suffix)) {
		suffix++;
	}

	const int removed = oldText.size() - prefix - suffix;
	const auto inserted = newText.mid(prefix, newText.size() - prefix - suffix);

	d->applying = true;
	if (removed > 0) {
		d->service->removeText(prefix, removed);
	}
	if (!inserted.isEmpty()) {
		d->service->insertText(prefix, inserted);
	}
	d->applying = false;
}
