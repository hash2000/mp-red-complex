#include "Libs/BaseWidgets/editor/highlights/handlers/html_highlight_handler.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_rules.h"
#include "Libs/BaseWidgets/editor/highlights/highlight_theme.h"

#include <QRegularExpression>

namespace {

/// Позиция `>` открывающего тега; кавычки в значениях атрибутов пропускаются.
int tagEnd(const QString& text, int from) {
	QChar quote;
	for (int index = from; index < text.size(); index++) {
		const QChar character = text.at(index);
		if (!quote.isNull()) {
			if (character == quote) {
				quote = QChar();
			}
			continue;
		}

		if (character == QLatin1Char('"') || character == QLatin1Char('\'')) {
			quote = character;
			continue;
		}

		if (character == QLatin1Char('>')) {
			return index;
		}
	}

	return -1;
}

bool isTagNameCharacter(const QChar character) {
	return character.isLetterOrNumber() || character == QLatin1Char('_')
		|| character == QLatin1Char('-') || character == QLatin1Char(':');
}

/// Имя тега, начиная с позиции после `<` (или `</`).
QString tagNameAt(const QString& text, int from, bool* closing) {
	int index = from;
	const bool isClosing = index < text.size() && text.at(index) == QLatin1Char('/');
	if (isClosing) {
		index++;
	}

	const int start = index;
	while (index < text.size() && isTagNameCharacter(text.at(index))) {
		index++;
	}

	if (closing) {
		*closing = isClosing;
	}

	return text.mid(start, index - start).toLower();
}

/// Язык содержимого для script/style по атрибуту type открывающего тега.
QString embeddedLanguage(const QString& tag, const QString& tagText) {
	if (tag == QLatin1String("style")) {
		return QStringLiteral("css");
	}

	static const QRegularExpression typeAttribute(
		QStringLiteral(R"(\btype\s*=\s*["']([^"']*)["'])"),
		QRegularExpression::CaseInsensitiveOption);
	const auto match = typeAttribute.match(tagText);
	if (!match.hasMatch()) {
		return QStringLiteral("javascript");
	}

	const auto type = match.captured(1).toLower();
	if (type.contains(QStringLiteral("json"))) {
		return QStringLiteral("json");
	}

	if (type.contains(QStringLiteral("javascript")) || type.contains(QStringLiteral("ecmascript"))
		|| type.contains(QStringLiteral("module")) || type.contains(QStringLiteral("babel"))) {
		return QStringLiteral("javascript");
	}

	// Неизвестный тип (`text/template` и подобные) не подсвечивается
	// языком script: содержимое остаётся нейтральным.
	return QString();
}

} // namespace

HtmlHighlightHandler::HtmlHighlightHandler(const HighlightTheme& theme,
	const SimpleHighlightRules& rules)
	: rules(rules)
	, commentFormat(theme.format(QStringLiteral("html"), QStringLiteral("comment")))
	, cdataFormat(theme.format(QStringLiteral("html"), QStringLiteral("cdata")))
	, serverFormat(theme.format(QStringLiteral("html"), QStringLiteral("server")))
	, textFormat(theme.format(QStringLiteral("html"), QStringLiteral("text")))
	, tagFormat(theme.format(QStringLiteral("html"), QStringLiteral("tag"))) {
}

HtmlHighlightHandler::~HtmlHighlightHandler() = default;

bool HtmlHighlightHandler::hasState() const {
	return true;
}

const QTextCharFormat* HtmlHighlightHandler::styleFormat(const QString& style) const {
	if (style == QLatin1String("comment")) {
		return commentFormat;
	}

	if (style == QLatin1String("cdata")) {
		return cdataFormat;
	}

	if (style == QLatin1String("server")) {
		return serverFormat;
	}

	return textFormat;
}

void HtmlHighlightHandler::highlightEmbedded(const QString& text, int from, int to,
	const QString& language, int& nestedState, const HighlightSpanVisitor& visitor) const {
	if (to <= from) {
		return;
	}

	if (const IHighlightHandler* handler = resolveLanguage(language)) {
		const QString content = text.mid(from, to - from);
		nestedState = handler->highlightLine(content, nestedState,
			[from, &visitor](const HighlightSpan& span) {
				visitor({ from + span.start, span.length, span.format });
			});
		return;
	}

	if (textFormat) {
		visitor({ from, to - from, textFormat });
	}
}

int HtmlHighlightHandler::highlightLine(const QString& text, int state,
	const HighlightSpanVisitor& visitor) const {
	State current = states.stateFor(state);

	// Общая разметка HTML (теги, атрибуты, сущности) применяется только к
	// обычному тексту и к строкам внутри открывающего тега. Внутри
	// комментария или содержимого script/style действуют их собственные
	// стили, и правила не должны оставлять в них посторонние фрагменты.
	if (current.kind == State::Kind::Normal || current.kind == State::Kind::OpenTag) {
		rules.highlightLine(text, 0, visitor);
	}

	const int length = static_cast<int>(text.size());
	int position = 0;

	while (position < length) {
		switch (current.kind) {
		case State::Kind::Raw: {
			const int end = text.indexOf(current.marker, position);
			const int spanEnd = end < 0 ? length : end + current.marker.size();
			if (const auto* format = styleFormat(current.style)) {
				visitor({ position, spanEnd - position, format });
			}

			if (end < 0) {
				position = length;
				break;
			}

			position = spanEnd;
			current = State();
			break;
		}

		case State::Kind::OpenTag: {
			const int end = tagEnd(text, position);
			if (end < 0) {
				position = length;
				break;
			}

			if (tagFormat) {
				visitor({ end, 1, tagFormat });
			}

			position = end + 1;
			if (current.language.isEmpty()) {
				current = State();
			}
			else {
				current.kind = State::Kind::Embedded;
				current.nestedState = 0;
			}
			break;
		}

		case State::Kind::Embedded: {
			const int close = text.indexOf(QStringLiteral("</") + current.tag, position,
				Qt::CaseInsensitive);
			highlightEmbedded(text, position, close < 0 ? length : close,
				current.language, current.nestedState, visitor);
			if (close < 0) {
				position = length;
				break;
			}

			// Закрывающий тег подсвечиваем сами: правила для этой строки
			// не применялись (строка началась внутри содержимого).
			const int end = tagEnd(text, close);
			if (tagFormat) {
				int nameEnd = close + 2;
				while (nameEnd < length && isTagNameCharacter(text.at(nameEnd))) {
					nameEnd++;
				}
				if (nameEnd > close) {
					visitor({ close, nameEnd - close, tagFormat });
				}
				if (end >= 0) {
					visitor({ end, 1, tagFormat });
				}
			}

			position = end < 0 ? length : end + 1;
			current = State();
			break;
		}

		case State::Kind::Normal: {
			const int open = text.indexOf(QLatin1Char('<'), position);
			if (open < 0) {
				position = length;
				break;
			}

			if (text.mid(open, 4) == QLatin1String("<!--")) {
				if (commentFormat) {
					visitor({ open, 4, commentFormat });
				}
				current.kind = State::Kind::Raw;
				current.style = QStringLiteral("comment");
				current.marker = QStringLiteral("-->");
				position = open + 4;
				break;
			}

			if (text.mid(open, 9) == QLatin1String("<![CDATA[")) {
				if (cdataFormat) {
					visitor({ open, 9, cdataFormat });
				}
				current.kind = State::Kind::Raw;
				current.style = QStringLiteral("cdata");
				current.marker = QStringLiteral("]]>");
				position = open + 9;
				break;
			}

			if (text.mid(open, 2) == QLatin1String("<?")) {
				if (serverFormat) {
					visitor({ open, 2, serverFormat });
				}
				current.kind = State::Kind::Raw;
				current.style = QStringLiteral("server");
				current.marker = QStringLiteral("?>");
				position = open + 2;
				break;
			}

			bool closing = false;
			const QString name = tagNameAt(text, open + 1, &closing);
			const int end = tagEnd(text, open);
			if (end < 0) {
				// Открывающий тег продолжается на следующей строке.
				// Вложенный язык бывает только у script/style: у остальных
				// тегов после `>` разбор возвращается в обычный текст.
				const bool executable = !closing
					&& (name == QLatin1String("script") || name == QLatin1String("style"));
				current.kind = State::Kind::OpenTag;
				current.tag = name;
				current.language = executable
					? embeddedLanguage(name, text.mid(open)) : QString();
				position = length;
				break;
			}

			if (!closing && (name == QLatin1String("script") || name == QLatin1String("style"))) {
				const QString language = embeddedLanguage(name, text.mid(open, end - open + 1));
				const int close = text.indexOf(QStringLiteral("</") + name, end + 1,
					Qt::CaseInsensitive);
				if (close < 0) {
					current.kind = State::Kind::Embedded;
					current.tag = name;
					current.language = language;
					highlightEmbedded(text, end + 1, length, language,
						current.nestedState, visitor);
					position = length;
					break;
				}

				highlightEmbedded(text, end + 1, close, language,
					current.nestedState, visitor);
				position = close;
				break;
			}

			position = end + 1;
			break;
		}
		}
	}

	return states.tokenFor(current);
}
