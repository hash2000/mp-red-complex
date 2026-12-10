#include "Content/CollabModule/widgets/collab_text_widget.h"
#include "Content/CollabModule/services/collab_service.h"
#include "Libs/Collab/text_replica.h"

#include <QTextCursor>

CollabTextWidget::CollabTextWidget(CollabService* service, QWidget* parent)
	: QPlainTextEdit(parent)
	, collabService(service) {
	setPlaceholderText(QStringLiteral("Совместный текст: изменения уходят пирам…"));

	if (collabService && collabService->text()) {
		setPlainText(collabService->text()->text());
	}

	connect(this, &QPlainTextEdit::textChanged, this, &CollabTextWidget::onTextEdited);
	connect(this, &QPlainTextEdit::cursorPositionChanged, this,
		&CollabTextWidget::onCursorMoved);

	if (collabService) {
		connect(collabService, &CollabService::textChanged, this,
			&CollabTextWidget::refreshFromModel);
	}
}

CollabService* CollabTextWidget::service() const {
	return collabService;
}

void CollabTextWidget::refreshFromModel() {
	if (!collabService || !collabService->text() || applying) {
		return;
	}

	const auto modelText = collabService->text()->text();
	if (toPlainText() == modelText) {
		return;
	}

	const int cursor = textCursor().position();
	applying = true;
	setPlainText(modelText);

	auto newCursor = textCursor();
	newCursor.setPosition(qBound(0, cursor, modelText.size()));
	setTextCursor(newCursor);
	applying = false;
}

void CollabTextWidget::onTextEdited() {
	if (applying || !collabService || !collabService->text()) {
		return;
	}

	const auto oldText = collabService->text()->text();
	const auto newText = toPlainText();
	if (oldText == newText) {
		return;
	}

	applyDiff(oldText, newText);
}

void CollabTextWidget::onCursorMoved() {
	if (applying || !collabService) {
		return;
	}
	collabService->updatePresence(textCursor().position());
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

	applying = true;
	if (removed > 0) {
		collabService->removeText(prefix, removed);
	}
	if (!inserted.isEmpty()) {
		collabService->insertText(prefix, inserted);
	}
	applying = false;
}
