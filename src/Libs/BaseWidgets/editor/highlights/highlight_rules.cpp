#include "Libs/BaseWidgets/editor/highlights/highlight_rules.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_theme.h"

#include <QDebug>

#include <algorithm>
#include <cstdint>

namespace {

/// Кандидат подсветки до отбора перекрывающихся фрагментов.
struct Candidate {
	int start = 0;
	int length = 0;
	const QTextCharFormat* format = nullptr;
	int priority = 0;
	/// Кандидат открывает многострочный блок и не закрылся на этой строке.
	bool openBlock = false;
	/// Номер блочного правила (для состояния следующей строки).
	size_t blockIndex = 0;
};

/// Отбирает неперекрывающиеся фрагменты: при одинаковом начале побеждает
/// более длинный, при равной длине — правило с меньшим приоритетом.
void keepNonOverlapping(std::vector<Candidate>& candidates) {
	if (candidates.empty()) {
		return;
	}

	std::sort(candidates.begin(), candidates.end(),
		[](const Candidate& left, const Candidate& right) {
			if (left.start != right.start) {
				return left.start < right.start;
			}
			if (left.length != right.length) {
				return left.length > right.length;
			}
			return left.priority < right.priority;
		});

	std::vector<Candidate> kept;
	kept.reserve(candidates.size());

	size_t index = 0;
	while (index < candidates.size()) {
		size_t best = index;
		size_t probe = index + 1;
		while (probe < candidates.size()
			&& candidates[probe].start == candidates[index].start) {
			if (candidates[probe].length > candidates[best].length
				|| (candidates[probe].length == candidates[best].length
					&& candidates[probe].priority < candidates[best].priority)) {
				best = probe;
			}
			probe++;
		}

		const Candidate& candidate = candidates[best];
		if (kept.empty() || candidate.start >= kept.back().start + kept.back().length) {
			kept.push_back(candidate);
		}

		index = probe;
	}

	candidates.swap(kept);
}

/// Число строк состояния: индекс блочного правила плюс один.
int stateForBlock(size_t blockIndex) {
	return static_cast<int>(blockIndex) + 1;
}

} // namespace

class SimpleHighlightRules::Private {
public:
	Private(SimpleHighlightRules* parent) : q(parent) {}
	SimpleHighlightRules* q;

	std::vector<HighlightRule> rules;
	/// Номера блочных правил: состояние `n` означает правило `blockRules[n - 1]`.
	std::vector<size_t> blockRules;
	/// Порядковый номер блочного правила для каждого правила (SIZE_MAX — не блок).
	std::vector<size_t> blockOrdinals;
};

SimpleHighlightRules::SimpleHighlightRules()
	: d(std::make_unique<Private>(this)) {
}

SimpleHighlightRules::~SimpleHighlightRules() = default;

bool HighlightRule::isValid() const {
	switch (kind) {
	case HighlightRule::Kind::Pattern:
		return !patternText.isEmpty() && pattern.isValid();
	case HighlightRule::Kind::Block:
		return !startText.isEmpty() && !endText.isEmpty()
			&& start.isValid() && end.isValid();
	}

	return false;
}

bool SimpleHighlightRules::addRule(HighlightRule rule) {
	if (!rule.isValid()) {
		qWarning() << "SimpleHighlightRules: invalid rule" << rule.patternText
			<< rule.startText << rule.endText;
		return false;
	}

	if (rule.kind == HighlightRule::Kind::Block) {
		d->blockRules.push_back(d->rules.size());
		d->blockOrdinals.push_back(d->blockRules.size() - 1);
	}
	else {
		d->blockOrdinals.push_back(SIZE_MAX);
	}

	d->rules.push_back(std::move(rule));
	return true;
}

void SimpleHighlightRules::clear() {
	d->rules.clear();
	d->blockRules.clear();
	d->blockOrdinals.clear();
}

void SimpleHighlightRules::resolveFormats(const HighlightTheme& theme,
	const QString& languageId) {
	for (auto& rule : d->rules) {
		rule.format = theme.format(languageId, rule.style);
		if (!rule.format) {
			qWarning() << "SimpleHighlightRules: style is not found:" << rule.style
				<< "for language" << languageId;
		}
	}
}

bool SimpleHighlightRules::isEmpty() const {
	return d->rules.empty();
}

bool SimpleHighlightRules::hasBlockRules() const {
	return !d->blockRules.empty();
}

const std::vector<HighlightRule>& SimpleHighlightRules::rules() const {
	return d->rules;
}

int SimpleHighlightRules::highlightLine(const QString& text, int state,
	const HighlightSpanVisitor& visitor) const {
	if (text.isEmpty()) {
		// Пустая строка не закрывает блок и не начинает новый.
		return (state > 0 && state <= static_cast<int>(d->blockRules.size())) ? state : 0;
	}
	const int length = static_cast<int>(text.size());
	int resume = 0;

	// Сначала закрываем открытый на предыдущих строках блок.
	if (state > 0) {
		if (state > static_cast<int>(d->blockRules.size())) {
			// Состояние от другой базы правил (сменился язык) — начинаем заново.
			state = 0;
		}
		else {
			const HighlightRule& rule = d->rules[d->blockRules[state - 1]];
			if (!rule.format) {
				state = 0;
			}
			else {
				const auto endMatch = rule.end.match(text);
				if (!endMatch.hasMatch()) {
					visitor({ 0, length, rule.format });
					return state;
				}

				const int end = static_cast<int>(endMatch.capturedEnd());
				visitor({ 0, end, rule.format });
				resume = end;
			}
		}
	}

	int nextState = 0;
	if (resume < length) {
		std::vector<Candidate> candidates;
		candidates.reserve(d->rules.size());

		for (size_t index = 0; index < d->rules.size(); index++) {
			const HighlightRule& rule = d->rules[index];
			if (!rule.format) {
				continue;
			}

			if (rule.kind == HighlightRule::Kind::Pattern) {
				auto matches = rule.pattern.globalMatch(text, resume);
				while (matches.hasNext()) {
					const auto match = matches.next();
					if (match.capturedLength() <= 0) {
						continue;
					}

					candidates.push_back({
						static_cast<int>(match.capturedStart()),
						static_cast<int>(match.capturedLength()),
						rule.format, rule.priority, false, 0 });
				}
				continue;
			}

			const auto startMatch = rule.start.match(text, resume);
			if (!startMatch.hasMatch() || startMatch.capturedLength() <= 0) {
				continue;
			}

			const int start = static_cast<int>(startMatch.capturedStart());
			const auto endMatch = rule.end.match(text,
				start + static_cast<int>(startMatch.capturedLength()));
			const bool closed = endMatch.hasMatch();
			const int spanEnd = closed ? static_cast<int>(endMatch.capturedEnd()) : length;

			candidates.push_back({
				start, spanEnd - start, rule.format, rule.priority, !closed,
				d->blockOrdinals[index] });
		}

		keepNonOverlapping(candidates);
		for (const Candidate& candidate : candidates) {
			visitor({ candidate.start, candidate.length, candidate.format });
			if (candidate.openBlock) {
				nextState = stateForBlock(candidate.blockIndex);
			}
		}
	}

	return nextState;
}
