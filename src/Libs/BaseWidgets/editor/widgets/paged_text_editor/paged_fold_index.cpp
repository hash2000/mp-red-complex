#include "Libs/BaseWidgets/editor/widgets/paged_text_editor/paged_fold_index.h"

#include <algorithm>

namespace {

constexpr int kCheckpointInterval = 500;

void sortRanges(QVector<PagedFoldRange>& ranges) {
	std::sort(ranges.begin(), ranges.end(),
		[](const PagedFoldRange& left, const PagedFoldRange& right) {
			if (left.startLine != right.startLine) {
				return left.startLine < right.startLine;
			}
			return left.endLine < right.endLine;
		});
	ranges.erase(std::remove_if(ranges.begin(), ranges.end(),
		[](const PagedFoldRange& range) {
			return range.endLine <= range.startLine;
		}), ranges.end());
}

QVector<PagedFoldRange> normalizedRanges(QVector<PagedFoldRange> ranges) {
	sortRanges(ranges);
	QVector<PagedFoldRange> result;
	for (const PagedFoldRange& range : ranges) {
		// Соседние блоки (один заканчивается на N, другой начинается на N+1)
		// остаются самостоятельными: иначе два свёрнутых блока сливались бы
		// в один диапазон и скрывали лишние строки.
		if (!result.isEmpty() && range.startLine <= result.last().endLine) {
			result.last().endLine = qMax(result.last().endLine, range.endLine);
			continue;
		}
		result.append(range);
	}
	return result;
}

int indentationOf(const QString& text) {
	int width = 0;
	for (const QChar ch : text) {
		if (ch == QLatin1Char(' ')) {
			width++;
		}
		else if (ch == QLatin1Char('\t')) {
			width += 2;
		}
		else {
			break;
		}
	}
	return width;
}

class Scanner {
public:
	Scanner(const PagedFoldConfig& config, PagedFoldState state)
		: config(config), state(std::move(state)) {
		if (config.rules && this->state.ruleStarts.size()
			!= config.rulePatterns.size()) {
			this->state.ruleStarts.fill(-1, config.rulePatterns.size());
		}
	}

	void scanLine(int line, const QString& text) {
		if (config.rules) {
			scanRules(line, text);
		}
		if (config.fences) {
			scanFence(line, text);
		}
		if (config.indent) {
			scanIndent(line, text);
		}
		if (config.brackets) {
			scanBrackets(line, text);
		}
		if (config.xml) {
			scanXml(line, text);
		}
	}

	void finish(int lineCount) {
		// Открытые YAML-блоки закрываются последней значимой строкой.
		if (config.indent) {
			while (!state.indentStack.isEmpty()) {
				const auto open = state.indentStack.takeLast();
				if (state.lastMeaningfulLine > open.first) {
					ranges.append({ open.first, state.lastMeaningfulLine });
				}
			}
		}
		Q_UNUSED(lineCount);
	}

	PagedFoldState state;
	QVector<PagedFoldRange> ranges;

private:
	void scanRules(int line, const QString& text) {
		for (int index = 0; index < config.rulePatterns.size(); index++) {
			const PagedFoldRule& rule = config.rulePatterns.at(index);
			if (state.ruleStarts[index] >= 0) {
				if (rule.end.match(text).hasMatch()) {
					ranges.append({ state.ruleStarts[index], line });
					state.ruleStarts[index] = -1;
				}
				continue;
			}

			const auto startMatch = rule.start.match(text);
			if (!startMatch.hasMatch()) {
				continue;
			}

			const auto endMatch = rule.end.match(text, startMatch.capturedEnd());
			if (endMatch.hasMatch()) {
				ranges.append({ line, line });
			}
			else {
				state.ruleStarts[index] = line;
			}
		}
	}

	void scanFence(int line, const QString& text) {
		const QString trimmed = text.trimmed();
		const bool marker = trimmed.startsWith(QLatin1String("```"))
			|| trimmed.startsWith(QLatin1String("~~~"));
		if (!marker) {
			return;
		}

		if (state.fenceStart < 0) {
			state.fenceStart = line;
		}
		else if (line > state.fenceStart) {
			ranges.append({ state.fenceStart, line });
			state.fenceStart = -1;
		}
	}

	void scanIndent(int line, const QString& text) {
		const QString trimmed = text.trimmed();
		if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#'))) {
			return;
		}

		const int indent = indentationOf(text);
		while (!state.indentStack.isEmpty()
			&& indent <= state.indentStack.last().second) {
			const auto open = state.indentStack.takeLast();
			if (state.lastMeaningfulLine > open.first) {
				ranges.append({ open.first, state.lastMeaningfulLine });
			}
		}
		state.indentStack.append({ line, indent });
		state.lastMeaningfulLine = line;
	}

	void scanBrackets(int line, const QString& text) {
		for (int pos = 0; pos < text.size();) {
			if (state.inBlockComment) {
				const int end = text.indexOf(QLatin1String("*/"), pos);
				if (end < 0) {
					return;
				}
				state.inBlockComment = false;
				pos = end + 2;
				continue;
			}
			if (!state.quote.isNull()) {
				const QChar ch = text.at(pos);
				if (ch == QLatin1Char('\\') && pos + 1 < text.size()) {
					pos += 2;
					continue;
				}
				if (ch == state.quote) {
					state.quote = QChar();
				}
				pos++;
				continue;
			}

			const QChar ch = text.at(pos);
			if (ch == QLatin1Char('/') && pos + 1 < text.size()) {
				if (text.at(pos + 1) == QLatin1Char('/')) {
					return;
				}
				if (text.at(pos + 1) == QLatin1Char('*')) {
					state.inBlockComment = true;
					pos += 2;
					continue;
				}
			}
			if (ch == QLatin1Char('"') || ch == QLatin1Char('\'')
				|| ch == QLatin1Char('`')) {
				state.quote = ch;
				pos++;
				continue;
			}

			if (ch == QLatin1Char('{') || ch == QLatin1Char('[')
				|| ch == QLatin1Char('(')) {
				state.bracketChars.append(ch);
				state.bracketStarts.append(line);
			}
			else if (ch == QLatin1Char('}') || ch == QLatin1Char(']')
				|| ch == QLatin1Char(')')) {
				const QChar opening = ch == QLatin1Char('}') ? QLatin1Char('{')
					: (ch == QLatin1Char(']') ? QLatin1Char('[') : QLatin1Char('('));
				if (!state.bracketChars.isEmpty()
					&& state.bracketChars.last() == opening) {
					const int start = state.bracketStarts.takeLast();
					state.bracketChars.removeLast();
					ranges.append({ start, line });
				}
			}
			pos++;
		}

		// Незакрытая кавычка не переносится на следующую строку: иначе
		// скобки во всех последующих строках считались бы строкой.
		state.quote = QChar();
	}

	void scanXml(int line, const QString& text) {
		static const QRegularExpression tag(
			QStringLiteral(R"(<\s*(/?)\s*([A-Za-z_][\w:.-]*)([^>]*)>)"));

		for (int pos = 0; pos < text.size();) {
			if (state.inXmlComment) {
				const int end = text.indexOf(QLatin1String("-->"), pos);
				if (end < 0) {
					return;
				}
				state.inXmlComment = false;
				pos = end + 3;
				continue;
			}
			if (state.inCdata) {
				const int end = text.indexOf(QLatin1String("]]>"), pos);
				if (end < 0) {
					return;
				}
				state.inCdata = false;
				pos = end + 3;
				continue;
			}

			if (text.mid(pos, 4) == QLatin1String("<!--")) {
				const int end = text.indexOf(QLatin1String("-->"), pos + 4);
				if (end < 0) {
					state.inXmlComment = true;
					return;
				}
				pos = end + 3;
				continue;
			}
			if (text.mid(pos, 9) == QLatin1String("<![CDATA[")) {
				const int end = text.indexOf(QLatin1String("]]>"), pos + 9);
				if (end < 0) {
					state.inCdata = true;
					return;
				}
				pos = end + 3;
				continue;
			}

			const auto match = tag.match(text, pos);
			if (!match.hasMatch() || match.capturedStart() != pos) {
				pos++;
				continue;
			}

			const bool closing = !match.captured(1).isEmpty();
			const QString name = match.captured(2);
			const bool selfClosing = match.captured(3).trimmed()
				.endsWith(QLatin1Char('/'));
			if (closing) {
				for (int index = state.xmlNames.size() - 1; index >= 0; index--) {
					if (state.xmlNames.at(index) != name) {
						continue;
					}
					const int start = state.xmlStarts.at(index);
					if (line > start) {
						const QString lower = name.toLower();
						const QString language = lower == QLatin1String("style")
							? QStringLiteral("css")
							: (lower == QLatin1String("script")
								? QStringLiteral("javascript") : QString());
						ranges.append({ start, line, language });
					}
					state.xmlNames.resize(index);
					state.xmlStarts.resize(index);
					break;
				}
			}
			else if (!selfClosing) {
				state.xmlNames.append(name);
				state.xmlStarts.append(line);
			}
			pos = match.capturedEnd();
		}
	}

	const PagedFoldConfig& config;
};

/// Блоки CSS/JS внутри HTML: внешние теги находит XML-сканер, а скобки
/// содержимого разбираются отдельным проходом с языком блока.
QVector<PagedFoldRange> scanEmbeddedBlocks(PagedDocumentBuffer buffer,
	int lineCount, const std::shared_ptr<std::atomic_bool>& cancel) {
	QVector<PagedFoldRange> result;
	static const QRegularExpression openTag(
		QStringLiteral(R"(<\s*(style|script)\b[^>]*>)"),
		QRegularExpression::CaseInsensitiveOption);
	static const QRegularExpression closeTag(
		QStringLiteral(R"(</\s*(style|script)\s*>)"),
		QRegularExpression::CaseInsensitiveOption);

	int openLine = -1;
	QString language;
	for (int line = 0; line < lineCount; line++) {
		if (cancel && cancel->load()) {
			return {};
		}

		const QString text = buffer.lineAt(line);
		if (openLine < 0) {
			const auto match = openTag.match(text);
			if (match.hasMatch() && !match.captured(0).trimmed()
				.endsWith(QLatin1String("/>"))) {
				openLine = line;
				language = match.captured(1).toLower() == QLatin1String("style")
					? QStringLiteral("css") : QStringLiteral("javascript");
				// `<style>…</style>` в одной строке не образует блока.
				if (closeTag.match(text).hasMatch()) {
					openLine = -1;
					language.clear();
				}
			}
			continue;
		}

		if (!closeTag.match(text).hasMatch()) {
			continue;
		}

		if (line > openLine + 1) {
			PagedFoldConfig config;
			config.brackets = true;
			Scanner scanner(config, PagedFoldState());
			for (int inner = openLine + 1; inner < line; inner++) {
				if (cancel && cancel->load()) {
					return {};
				}
				scanner.scanLine(inner, buffer.lineAt(inner));
			}
			scanner.finish(line);
			for (PagedFoldRange range : scanner.ranges) {
				range.language = language;
				range.embeddedContent = true;
				result.append(range);
			}
		}
		openLine = -1;
		language.clear();
	}
	return result;
}

} // namespace

bool PagedFoldState::operator==(const PagedFoldState& other) const {
	return ruleStarts == other.ruleStarts
		&& xmlNames == other.xmlNames
		&& xmlStarts == other.xmlStarts
		&& indentStack == other.indentStack
		&& bracketChars == other.bracketChars
		&& bracketStarts == other.bracketStarts
		&& fenceStart == other.fenceStart
		&& lastMeaningfulLine == other.lastMeaningfulLine
		&& inXmlComment == other.inXmlComment
		&& inCdata == other.inCdata
		&& inBlockComment == other.inBlockComment
		&& quote == other.quote;
}

void PagedFoldState::shiftLines(int from, int delta) {
	const auto shift = [from, delta](int& line) {
		if (line >= from) {
			line += delta;
		}
	};
	for (int& line : ruleStarts) {
		shift(line);
	}
	for (int& line : xmlStarts) {
		shift(line);
	}
	for (auto& entry : indentStack) {
		shift(entry.first);
	}
	for (int& line : bracketStarts) {
		shift(line);
	}
	shift(fenceStart);
	shift(lastMeaningfulLine);
}

PagedFoldIndex buildFoldIndex(PagedDocumentBuffer buffer,
	const PagedFoldConfig& config, int lineCount,
	const std::shared_ptr<std::atomic_bool>& cancel) {
	PagedFoldIndex index;
	if (lineCount <= 0
		|| (!config.rules && !config.fences && !config.indent
			&& !config.brackets && !config.xml)) {
		return index;
	}

	PagedFoldState initial;
	if (config.rules) {
		initial.ruleStarts.fill(-1, config.rulePatterns.size());
	}
	Scanner scanner(config, std::move(initial));
	for (int line = 0; line < lineCount; line++) {
		if (cancel && cancel->load()) {
			return index;
		}
		scanner.scanLine(line, buffer.lineAt(line));
		if ((line + 1) % kCheckpointInterval == 0) {
			index.checkpoints.append({ line, scanner.state });
		}
	}
	scanner.finish(lineCount);

	index.ranges = scanner.ranges;
	if (config.xml && config.embedded) {
		index.ranges.append(scanEmbeddedBlocks(std::move(buffer), lineCount, cancel));
	}
	sortRanges(index.ranges);
	index.checkpoints.append({ lineCount - 1, scanner.state });
	return index;
}

QVector<PagedFoldRange> collapseNestedRanges(QVector<PagedFoldRange> ranges) {
	return normalizedRanges(std::move(ranges));
}

namespace {

void shiftIndex(PagedFoldIndex& index, int from, int delta) {
	if (delta == 0) {
		return;
	}
	for (PagedFoldRange& range : index.ranges) {
		if (range.startLine >= from) {
			range.startLine += delta;
			range.endLine += delta;
		}
		else if (range.endLine >= from) {
			range.endLine += delta;
		}
	}
	for (PagedFoldCheckpoint& checkpoint : index.checkpoints) {
		if (checkpoint.line >= from) {
			checkpoint.line += delta;
			checkpoint.state.shiftLines(from, delta);
		}
	}
}

PagedFoldState initialState(const PagedFoldConfig& config) {
	PagedFoldState state;
	if (config.rules) {
		state.ruleStarts.fill(-1, config.rulePatterns.size());
	}
	return state;
}

} // namespace

PagedFoldIndex updateFoldIndex(PagedDocumentBuffer buffer,
	const PagedFoldConfig& config, int lineCount,
	const PagedFoldIndex& previous, int editedLine, int lineDelta,
	const std::shared_ptr<std::atomic_bool>& cancel) {
	if (previous.checkpoints.isEmpty() || editedLine < 0) {
		return PagedFoldIndex();
	}

	PagedFoldIndex shifted = previous;
	shiftIndex(shifted, editedLine, lineDelta);

	int checkpointIndex = -1;
	for (int index = 0; index < shifted.checkpoints.size(); index++) {
		if (shifted.checkpoints.at(index).line < editedLine) {
			checkpointIndex = index;
		}
		else {
			break;
		}
	}

	const int startLine = checkpointIndex >= 0
		? shifted.checkpoints.at(checkpointIndex).line + 1 : 0;
	if (startLine >= lineCount) {
		return PagedFoldIndex();
	}

	PagedFoldState state = checkpointIndex >= 0
		? shifted.checkpoints.at(checkpointIndex).state : initialState(config);
	Scanner scanner(config, std::move(state));
	QVector<PagedFoldCheckpoint> newCheckpoints;

	int stopLine = -1;
	PagedFoldIndex result;
	for (int line = startLine; line < lineCount; line++) {
		if (cancel && cancel->load()) {
			return PagedFoldIndex();
		}

		scanner.scanLine(line, buffer.lineAt(line));
		if ((line + 1) % kCheckpointInterval == 0) {
			newCheckpoints.append({ line, scanner.state });
		}

		for (int index = 0; index < shifted.checkpoints.size(); index++) {
			const PagedFoldCheckpoint& checkpoint = shifted.checkpoints.at(index);
			if (checkpoint.line != line || line <= editedLine) {
				continue;
			}
			if (checkpoint.state == scanner.state) {
				stopLine = line;
				break;
			}
		}
		if (stopLine >= 0) {
			break;
		}
	}

	if (stopLine < 0) {
		// Структура изменилась дальше ближайшей контрольной точки:
		// надёжнее пересчитать файл полностью.
		return buildFoldIndex(buffer, config, lineCount, cancel);
	}

	// Диапазоны до начала локального скана и после найденной точки остаются
	// прежними (со сдвигом строк); средняя часть заменяется новой.
	for (const PagedFoldRange& range : shifted.ranges) {
		if (range.endLine < startLine) {
			result.ranges.append(range);
		}
		else if (range.startLine > stopLine) {
			result.ranges.append(range);
		}
		else if (range.startLine < startLine && range.endLine > stopLine) {
			// Блок, охватывающий весь пересканированный участок.
			result.ranges.append(range);
		}
		else if (range.endLine > stopLine) {
			// Блок начался внутри участка, но закрывается после точки
			// остановки: его ещё нельзя восстановить из нового скана.
			result.ranges.append(range);
		}
	}
	result.ranges.append(scanner.ranges);
	if (config.xml && config.embedded) {
		// Вложенные блоки CSS/JS пересобираются по всему документу: их
		// состояние не входит в контрольные точки XML-сканера.
		result.ranges.erase(std::remove_if(result.ranges.begin(),
			result.ranges.end(), [](const PagedFoldRange& range) {
				return range.embeddedContent;
			}), result.ranges.end());
		result.ranges.append(scanEmbeddedBlocks(buffer, lineCount, cancel));
	}
	sortRanges(result.ranges);

	for (int index = 0; index < shifted.checkpoints.size(); index++) {
		const PagedFoldCheckpoint& checkpoint = shifted.checkpoints.at(index);
		if (checkpoint.line < startLine) {
			result.checkpoints.append(checkpoint);
		}
		else if (checkpoint.line > stopLine) {
			result.checkpoints.append(checkpoint);
		}
	}
	result.checkpoints.append(newCheckpoints);
	result.checkpoints.append({ stopLine, scanner.state });
	std::sort(result.checkpoints.begin(), result.checkpoints.end(),
		[](const PagedFoldCheckpoint& left, const PagedFoldCheckpoint& right) {
			return left.line < right.line;
		});
	return result;
}
