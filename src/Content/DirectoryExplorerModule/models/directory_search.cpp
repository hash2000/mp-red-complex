#include "Content/DirectoryExplorerModule/models/directory_search.h"

#include <QStringDecoder>

namespace {

/// Текст запроса для режима `Plain`: ищется как есть.
bool containsCaseAware(const QString& text, const QString& pattern, bool caseSensitive) {
	if (pattern.isEmpty()) {
		return true;
	}

	return text.contains(pattern, caseSensitive
		? Qt::CaseSensitive : Qt::CaseInsensitive);
}

} // namespace

QString DirectorySearchMatcher::simplifiedExpression(const QString& pattern) {
	QString result;
	result.reserve(pattern.size() * 2);
	for (int index = 0; index < pattern.size(); index++) {
		const QChar character = pattern.at(index);
		if (character == QLatin1Char('\\') && index + 1 < pattern.size()) {
			const QChar next = pattern.at(index + 1);
			if (next == QLatin1Char('r')) {
				result.append(QStringLiteral("\\r"));
				index++;
				continue;
			}
			if (next == QLatin1Char('n')) {
				result.append(QStringLiteral("\\n"));
				index++;
				continue;
			}
			if (next == QLatin1Char('t')) {
				result.append(QStringLiteral("\\t"));
				index++;
				continue;
			}
			if (next == QLatin1Char('*')) {
				// Экранированная звёздочка — обычный символ.
				result.append(QRegularExpression::escape(QString(next)));
				index++;
				continue;
			}

			// Экранированный символ — это сам символ, без спецсмысла.
			result.append(QRegularExpression::escape(QString(next)));
			index++;
			continue;
		}

		if (character == QLatin1Char('*')) {
			result.append(QStringLiteral(".*"));
			continue;
		}

		result.append(QRegularExpression::escape(QString(character)));
	}

	return result;
}

DirectorySearchMatcher::DirectorySearchMatcher(const DirectorySearchQuery& query)
	: _query(query) {
	if (_query.text.isEmpty()) {
		_valid = false;
		_error = QStringLiteral("Пустой запрос поиска");
		return;
	}

	if (!_query.byName && !_query.byContents) {
		_valid = false;
		_error = QStringLiteral("Не выбран ни один способ поиска");
		return;
	}

	QString expression;
	switch (_query.pattern) {
	case DirectorySearchPattern::Regex:
		expression = _query.text;
		break;
	case DirectorySearchPattern::Simplified:
		expression = simplifiedExpression(_query.text);
		break;
	case DirectorySearchPattern::Plain:
		return;
	}

	QRegularExpression::PatternOptions options = QRegularExpression::NoPatternOption;
	if (!_query.caseSensitive) {
		options |= QRegularExpression::CaseInsensitiveOption;
	}

	_expression.setPattern(expression);
	_expression.setPatternOptions(options);
	if (!_expression.isValid()) {
		_valid = false;
		_error = _expression.errorString();
	}
}

bool DirectorySearchMatcher::isValid() const {
	return _valid;
}

QString DirectorySearchMatcher::error() const {
	return _error;
}

bool DirectorySearchMatcher::matches(const QString& text) const {
	if (!_valid) {
		return false;
	}

	if (_query.pattern != DirectorySearchPattern::Plain) {
		return _expression.match(text).hasMatch();
	}

	return containsCaseAware(text, _query.text, _query.caseSensitive);
}

bool DirectorySearchMatcher::matchesName(const QString& name) const {
	return matches(name);
}

bool DirectorySearchMatcher::matchesContent(const QByteArray& data) const {
	if (!_valid || !looksLikeText(data)) {
		return false;
	}

	QStringDecoder decoder(QStringConverter::Utf8);
	const QString text = decoder.decode(data);
	return matches(text);
}

bool DirectorySearchMatcher::looksLikeText(const QByteArray& data) {
	const int limit = qMin(data.size(), 8192);
	for (int index = 0; index < limit; index++) {
		if (data.at(index) == '\0') {
			return false;
		}
	}

	return true;
}
