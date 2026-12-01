#include "Libs/BaseWidgets/editor/highlights/highlighter.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_handler.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_span.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"

#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextLayout>

class Highlighter::Private {
public:
	Private(Highlighter* parent) : q(parent) {}
	Highlighter* q;

	const LanguageService* languages = nullptr;
	const HighlightLanguage* language = nullptr;

	bool lazy = false;
	/// Подсветка включена: false — форматы сняты и правила не выполняются.
	bool enabled = true;
	int visibleFirst = 0;
	int visibleLast = 0;
	/// Диапазон, для которого форматы уже посчитаны: повторный вызов
	/// refreshVisibleBlocks() без прокрутки не должен ничего пересчитывать.
	int refreshedFirst = -1;
	int refreshedLast = -1;

	bool isVisible(int blockNumber) const {
		return blockNumber >= visibleFirst && blockNumber <= visibleLast;
	}

	/// Применить язык: старые форматы снимаются, подсветка пересчитывается.
	void applyLanguage(const HighlightLanguage* value);
	void applyLanguageAndRehighlight(const HighlightLanguage* value);
};

void Highlighter::Private::applyLanguage(const HighlightLanguage* value) {
	language = value;
	refreshedFirst = -1;
	refreshedLast = -1;
}

void Highlighter::Private::applyLanguageAndRehighlight(const HighlightLanguage* value) {
	applyLanguage(value);

	// После смены языка старые форматы не должны оставаться: в ленивом
	// режиме rehighlight() покрасит только видимые строки.
	q->clearFormats();
	if (!enabled) {
		return;
	}

	if (lazy) {
		q->refreshVisibleBlocks();
	}
	else {
		q->rehighlight();
	}
}

Highlighter::Highlighter(const LanguageService* languages, QTextDocument* parent)
	: QSyntaxHighlighter(parent)
	, d(std::make_unique<Private>(this)) {
	d->languages = languages;
}

Highlighter::~Highlighter() = default;

const HighlightLanguage* Highlighter::language() const {
	return d->language;
}

bool Highlighter::setLanguage(const QString& language) {
	const HighlightLanguage* resolved = d->languages
		? d->languages->language(language) : nullptr;
	if (resolved == d->language) {
		return resolved != nullptr;
	}

	d->applyLanguageAndRehighlight(resolved);
	return resolved != nullptr;
}

bool Highlighter::setContentType(const QString& type) {
	const HighlightLanguage* resolved = d->languages
		? d->languages->languageForMimeType(type) : nullptr;
	if (resolved == d->language) {
		return resolved != nullptr;
	}

	d->applyLanguageAndRehighlight(resolved);
	return resolved != nullptr;
}

bool Highlighter::setLanguageForFile(const QString& path) {
	const HighlightLanguage* resolved = d->languages
		? d->languages->languageForFile(path) : nullptr;
	if (resolved == d->language) {
		return resolved != nullptr;
	}

	d->applyLanguageAndRehighlight(resolved);
	return resolved != nullptr;
}

bool Highlighter::isLazyMode() const {
	return d->lazy;
}

void Highlighter::setLazyMode(bool lazy) {
	// Только переключает режим: вызывающая сторона сама решает, когда
	// пересчитывать подсветку (rehighlight() или refreshVisibleBlocks()).
	d->lazy = lazy;
}

void Highlighter::setVisibleBlockRange(int first, int last) {
	if (first < 0) {
		first = 0;
	}
	if (last < first) {
		last = first;
	}

	d->visibleFirst = first;
	d->visibleLast = last;
}

bool Highlighter::isEnabled() const {
	return d->enabled;
}

void Highlighter::setEnabled(bool enabled) {
	if (d->enabled == enabled) {
		return;
	}

	d->enabled = enabled;
	if (!enabled) {
		// Убираем и старые цвета: выключенная подсветка не должна
		// оставлять разукрашенный текст.
		clearFormats();
		return;
	}

	if (!d->language) {
		return;
	}

	if (d->lazy) {
		refreshVisibleBlocks();
	}
	else {
		rehighlight();
	}
}

void Highlighter::refreshVisibleBlocks() {
	QTextDocument* doc = document();
	if (!doc || !d->language || !d->enabled) {
		return;
	}

	const int last = qMin(d->visibleLast, doc->blockCount() - 1);
	if (d->visibleFirst == d->refreshedFirst && last == d->refreshedLast) {
		return;
	}

	// Состояние разбора за пределами видимой области неизвестно: начинаем
	// с чистого состояния на первой видимой строке.
	QTextBlock first = doc->findBlockByNumber(d->visibleFirst);
	if (first.previous().isValid()) {
		first.previous().setUserState(0);
	}

	QTextBlock block = first;
	for (int number = d->visibleFirst; block.isValid() && number <= last;
		number++, block = block.next()) {
		rehighlightBlock(block);
	}

	d->refreshedFirst = d->visibleFirst;
	d->refreshedLast = last;
}

void Highlighter::clearFormats() {
	QTextDocument* doc = document();
	if (!doc) {
		return;
	}

	QTextCursor cursor(doc);
	cursor.beginEditBlock();
	for (QTextBlock block = doc->begin(); block.isValid(); block = block.next()) {
		if (QTextLayout* layout = block.layout()) {
			layout->clearFormats();
		}
	}
	cursor.endEditBlock();

	// Форматы живут в раскладке, а не в тексте: без этого документ
	// не узнал бы, что видимые строки нужно перерисовать.
	doc->markContentsDirty(0, doc->characterCount());

	d->refreshedFirst = -1;
	d->refreshedLast = -1;
}

void Highlighter::highlightBlock(const QString& text) {
	if (!d->language || !d->language->handler) {
		setCurrentBlockState(0);
		return;
	}

	// Документ с слишком длинной строкой не подсвечивается целиком:
	// вызывающая сторона снимает запрет, когда строка станет короче.
	if (!d->enabled) {
		setCurrentBlockState(0);
		return;
	}

	// Защита на случай, если длинную строку ещё не заметили снаружи:
	// регулярные выражения на ней растут квадратично и подвешивают ввод.
	if (text.length() > MaxHighlightedBlockLength) {
		setCurrentBlockState(0);
		return;
	}

	// В ленивом режиме невидимые строки остаются без формата до прокрутки.
	if (d->lazy && !d->isVisible(currentBlock().blockNumber())) {
		setCurrentBlockState(0);
		return;
	}

	int state = previousBlockState();
	if (state < 0) {
		state = 0;
	}

	const int next = d->language->handler->highlightLine(text, state,
		[this](const HighlightSpan& span) {
			if (span.format && span.length > 0) {
				setFormat(span.start, span.length, *span.format);
			}
		});
	setCurrentBlockState(next);
}
