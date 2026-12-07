#include "Libs/BaseWidgets/editor/widgets/paged_text_editor/paged_text_highlighter.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_handler.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_language.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_span.h"
#include "Libs/BaseWidgets/editor/highlights/highlighter.h"
#include "Libs/BaseWidgets/editor/languages/language_service.h"

#include <QtGlobal>

namespace {

/// Как часто сохранять состояние разбора. Чем реже, тем меньше памяти
/// на больших файлах и тем больше строк пересчитывается при прыжке.
constexpr int kStateCheckpointInterval = 512;

/// Сколько строк максимум пересчитывать назад при прыжке в неизвестное место:
/// предохраняет от зависания на файле в сотни тысяч строк.
constexpr int kMaxStateScan = 20000;

} // namespace

void PagedTextHighlighter::setLanguageService(const LanguageService* service) {
	if (languageService == service) {
		return;
	}

	languageService = service;
	invalidateAll();
}

void PagedTextHighlighter::setLanguage(const HighlightLanguage* language) {
	if (highlightingLanguage == language) {
		return;
	}

	highlightingLanguage = language;
	invalidateAll();
}

const HighlightLanguage* PagedTextHighlighter::language() const {
	return highlightingLanguage;
}

void PagedTextHighlighter::setFontScale(qreal scale) {
	fontScaleValue = scale > 0 ? scale : 1.0;
}

qreal PagedTextHighlighter::fontScale() const {
	return fontScaleValue;
}

void PagedTextHighlighter::setLineSource(std::function<QString(int)> source) {
	lineSource = std::move(source);
	invalidateAll();
}

void PagedTextHighlighter::setLineCount(int count) {
	// Кэш состояния не сбрасывается: после правки вызывающая сторона сама
	// говорит, с какой строки он устарел (invalidateFrom), а при открытии
	// файла вызывает invalidateAll().
	lineCount = qMax(0, count);
}

void PagedTextHighlighter::invalidateFrom(int line) {
	if (!highlightingLanguage || line <= 0) {
		invalidateAll();
		return;
	}

	// Состояние перед строкой `line` остаётся верным: правка меняет только
	// её и последующие строки.
	states.erase(states.upperBound(line), states.end());
}

void PagedTextHighlighter::invalidateAll() {
	states.clear();
	states.insert(0, 0);
}

int PagedTextHighlighter::stateAt(int line) const {
	if (!highlightingLanguage || !highlightingLanguage->handler
		|| !highlightingLanguage->handler->hasState()
		|| !lineSource || line <= 0) {
		return 0;
	}

	const int target = qMin(line, qMax(0, lineCount));
	auto it = states.upperBound(target);
	int current = 0;
	int state = 0;
	if (it != states.begin()) {
		--it;
		current = it.key();
		state = it.value();
	}

	// Слишком далеко от известной контрольной точки — начинаем заново
	// с ограниченного окна, чтобы не пересчитывать весь файл.
	if (target - current > kMaxStateScan) {
		current = target - kMaxStateScan;
		state = 0;
	}

	auto skip = [](const HighlightSpan&) {};
	for (; current < target; current++) {
		state = highlightingLanguage->handler->highlightLine(lineSource(current), state, skip);
		if ((current + 1) % kStateCheckpointInterval == 0) {
			states.insert(current + 1, state);
		}
	}

	states.insert(target, state);
	return state;
}

QVector<PagedTextSpan> PagedTextHighlighter::spansForLine(const QString& line) const {
	return spansForLine(-1, line);
}

QVector<PagedTextSpan> PagedTextHighlighter::spansForLine(int lineNumber,
	const QString& line) const {
	QVector<PagedTextSpan> spans;
	if (!highlightingLanguage || !highlightingLanguage->handler || line.isEmpty()) {
		return spans;
	}

	// Длинные строки не подсвечиваются: регулярные выражения на них
	// растут квадратично и подвешивают ввод (та же граница, что в Highlighter).
	if (line.size() > Highlighter::MaxHighlightedBlockLength) {
		return spans;
	}

	const int state = lineNumber >= 0 ? stateAt(lineNumber) : 0;
	highlightingLanguage->handler->highlightLine(line, state,
		[&spans, length = line.size(), scale = fontScaleValue](const HighlightSpan& span) {
			if (!span.format || span.length <= 0) {
				return;
			}

			const int from = qBound(0, span.start, static_cast<int>(length));
			const int to = qBound(0, span.start + span.length, static_cast<int>(length));
			if (to > from) {
				QTextCharFormat format = *span.format;
				// Масштабируются только форматы с явным размером: остальные
				// наследуют размер шрифта документа.
				const qreal pointSize = format.fontPointSize();
				if (pointSize > 0 && !qFuzzyCompare(scale, qreal(1.0))) {
					format.setFontPointSize(pointSize * scale);
				}
				spans.append({ from, to - from, format });
			}
		});
	return spans;
}
