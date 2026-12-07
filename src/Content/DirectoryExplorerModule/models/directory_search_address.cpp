#include "Content/DirectoryExplorerModule/models/directory_search_address.h"

#include <QByteArray>
#include <QPair>
#include <QUrl>

namespace {

QString encodeComponent(const QString& text) {
	// `*` не кодируется: шаблоны поиска (`*.txt`) в адресе читаются лучше, а
	// разбору это не мешает.
	return QString::fromUtf8(QUrl::toPercentEncoding(text, QByteArray(),
		QByteArray("*")));
}

QString decodeComponent(const QString& text) {
	return QUrl::fromPercentEncoding(text.toUtf8());
}

QString patternText(DirectorySearchPattern pattern) {
	switch (pattern) {
	case DirectorySearchPattern::Regex:
		return QStringLiteral("regex");
	case DirectorySearchPattern::Simplified:
		return QStringLiteral("simplified");
	case DirectorySearchPattern::Plain:
		break;
	}

	return QStringLiteral("plain");
}

DirectorySearchPattern patternFromText(const QString& text) {
	const auto value = text.trimmed();
	if (value.compare(QLatin1String("regex"), Qt::CaseInsensitive) == 0) {
		return DirectorySearchPattern::Regex;
	}
	if (value.compare(QLatin1String("simplified"), Qt::CaseInsensitive) == 0) {
		return DirectorySearchPattern::Simplified;
	}

	return DirectorySearchPattern::Plain;
}

/// Значение флага: одиночный ключ и пустое значение — true, `0`/`false`/`no`/
/// `off` — false.
bool flagValue(const QString& text) {
	const auto value = text.trimmed();
	if (value.isEmpty()) {
		return true;
	}

	return value.compare(QLatin1String("0"), Qt::CaseInsensitive) != 0
		&& value.compare(QLatin1String("false"), Qt::CaseInsensitive) != 0
		&& value.compare(QLatin1String("no"), Qt::CaseInsensitive) != 0
		&& value.compare(QLatin1String("off"), Qt::CaseInsensitive) != 0;
}

bool isKnownKey(const QString& key) {
	return key == QLatin1String("pattern")
		|| key == QLatin1String("name")
		|| key == QLatin1String("contents")
		|| key == QLatin1String("mode")
		|| key == QLatin1String("case")
		|| key == QLatin1String("recursive")
		|| key == QLatin1String("files")
		|| key == QLatin1String("dirs");
}

/// Применить известный параметр запроса; false — ключ неизвестен.
bool applyKnownParameter(const QString& key, const QString& value,
	DirectorySearchQuery& query) {
	if (key == QLatin1String("pattern")) {
		query.text = value;
	}
	else if (key == QLatin1String("name")) {
		query.byName = flagValue(value);
	}
	else if (key == QLatin1String("contents")) {
		query.byContents = flagValue(value);
	}
	else if (key == QLatin1String("mode")) {
		query.pattern = patternFromText(value);
	}
	else if (key == QLatin1String("case")) {
		query.caseSensitive = flagValue(value);
	}
	else if (key == QLatin1String("recursive")) {
		query.recursive = flagValue(value);
	}
	else if (key == QLatin1String("files")) {
		query.byFiles = flagValue(value);
	}
	else if (key == QLatin1String("dirs")) {
		query.byDirectories = flagValue(value);
	}
	else {
		return false;
	}

	return true;
}

/// Ключ массива `key[2]`: имя и индекс.
std::optional<QPair<QString, int>> arrayKey(const QString& key) {
	if (!key.endsWith(QLatin1Char(']'))) {
		return std::nullopt;
	}

	const int open = key.lastIndexOf(QLatin1Char('['));
	if (open <= 0) {
		return std::nullopt;
	}

	bool ok = false;
	const int index = key.mid(open + 1, key.size() - open - 2).toInt(&ok);
	if (!ok || index < 0) {
		return std::nullopt;
	}

	return qMakePair(key.left(open), index);
}

/// Параметры запроса в порядке вывода. `includeDefaults` — писать и значения
/// по умолчанию (канонический адрес), иначе только отличия (адрес для поля).
QStringList queryParameters(const DirectorySearchAddress& address,
	bool includeDefaults) {
	const auto& query = address.query;
	QStringList parameters;
	parameters.append(QStringLiteral("pattern=%1").arg(
		encodeComponent(query.text)));

	const auto includeFlag = [includeDefaults](bool value, bool defaultValue) {
		return includeDefaults || value != defaultValue;
	};

	if (includeFlag(query.byName, true)) {
		parameters.append(QStringLiteral("name=%1").arg(query.byName ? 1 : 0));
	}
	if (includeFlag(query.byContents, false)) {
		parameters.append(QStringLiteral("contents=%1")
			.arg(query.byContents ? 1 : 0));
	}
	if (includeDefaults || query.pattern != DirectorySearchPattern::Plain) {
		parameters.append(QStringLiteral("mode=%1").arg(patternText(query.pattern)));
	}
	if (includeFlag(query.caseSensitive, false)) {
		parameters.append(QStringLiteral("case=%1")
			.arg(query.caseSensitive ? 1 : 0));
	}
	if (includeFlag(query.recursive, false)) {
		parameters.append(QStringLiteral("recursive=%1")
			.arg(query.recursive ? 1 : 0));
	}
	if (includeFlag(query.byFiles, true)) {
		parameters.append(QStringLiteral("files=%1").arg(query.byFiles ? 1 : 0));
	}
	if (includeFlag(query.byDirectories, true)) {
		parameters.append(QStringLiteral("dirs=%1")
			.arg(query.byDirectories ? 1 : 0));
	}

	// Неизвестные параметры сохраняются как есть: одиночное значение —
	// `ключ=значение`, несколько — массив `ключ[0]=...&ключ[1]=...`.
	for (auto it = address.extraParameters.cbegin();
		it != address.extraParameters.cend(); ++it) {
		const auto key = encodeComponent(it.key());
		if (it.value().size() <= 1) {
			// Пустое значение пишется флагом: `param2` и `param2=` дают одно
			// и то же при разборе, но короткая запись читается лучше.
			if (it.value().isEmpty() || it.value().first().isEmpty()) {
				parameters.append(key);
			}
			else {
				parameters.append(QStringLiteral("%1=%2")
					.arg(key, encodeComponent(it.value().first())));
			}
			continue;
		}

		for (int index = 0; index < it.value().size(); index++) {
			parameters.append(QStringLiteral("%1[%2]=%3")
				.arg(key).arg(index).arg(encodeComponent(it.value().at(index))));
		}
	}

	return parameters;
}

/// Текст каталога для поля ввода: читаемый путь для локальных источников и
/// полный адрес для zip/http, где читаемый путь не разбирается сам по себе.
/// Если в тексте есть `?`, которая отделяет запрос, он кодируется.
QString displayRootText(const DirectoryAddress& root) {
	QString text;
	switch (root.scheme()) {
	case DirectoryAddress::Scheme::File:
	case DirectoryAddress::Scheme::Lan:
		text = root.nativePath();
		break;
	default:
		break;
	}

	if (text.isEmpty()) {
		text = root.toString();
	}

	if (text.contains(QLatin1Char('?'))) {
		return encodeComponent(text);
	}

	return text;
}

} // namespace

std::optional<DirectorySearchAddress> DirectorySearchAddress::parse(
	const QString& text, const DirectoryAddress& base) {
	const QString prefix = QStringLiteral("search://");
	if (!text.startsWith(prefix, Qt::CaseInsensitive)) {
		return std::nullopt;
	}

	const QString body = text.mid(prefix.size());
	const int queryStart = body.indexOf(QLatin1Char('?'));
	const QString addressText = queryStart >= 0 ? body.left(queryStart) : body;
	const QString queryText = queryStart >= 0 ? body.mid(queryStart + 1) : QString();

	const auto root = DirectoryAddress::parse(decodeComponent(addressText), base);
	if (!root) {
		return std::nullopt;
	}

	DirectorySearchAddress result;
	result.root = *root;
	// По умолчанию повторяются настройки поиска: по имени, без содержимого,
	// без рекурсии, файлы и каталоги.
	result.query.byName = true;
	result.query.byContents = false;
	result.query.recursive = false;
	result.query.byFiles = true;
	result.query.byDirectories = true;

	// Массивы собираются по индексам, остальные неизвестные параметры — в
	// порядке появления.
	QMap<QString, QMap<int, QString>> arrays;
	for (const auto& token : queryText.split(QLatin1Char('&'), Qt::SkipEmptyParts)) {
		const int separator = token.indexOf(QLatin1Char('='));
		const QString rawKey = separator >= 0 ? token.left(separator) : token;
		const QString rawValue = separator >= 0 ? token.mid(separator + 1) : QString();
		if (rawKey.isEmpty()) {
			continue;
		}

		const QString key = decodeComponent(rawKey).trimmed();
		const QString value = decodeComponent(rawValue);
		if (key.isEmpty()) {
			continue;
		}

		if (const auto array = arrayKey(key)) {
			if (isKnownKey(array->first)) {
				applyKnownParameter(array->first, value, result.query);
			}
			else {
				arrays[array->first][array->second] = value;
			}
			continue;
		}

		if (!applyKnownParameter(key, value, result.query)) {
			result.extraParameters[key].append(value);
		}
	}

	for (auto it = arrays.cbegin(); it != arrays.cend(); ++it) {
		auto& values = result.extraParameters[it.key()];
		for (const auto& value : it.value()) {
			values.append(value);
		}
	}

	return result;
}

QString DirectorySearchAddress::toString() const {
	return QStringLiteral("search://%1?%2")
		.arg(encodeComponent(root.toString()),
			queryParameters(*this, true).join(QLatin1Char('&')));
}

QString DirectorySearchAddress::display() const {
	const auto parameters = queryParameters(*this, false).join(QLatin1Char('&'));
	return QStringLiteral("%1?%2").arg(displayRootText(root), parameters);
}

QString DirectorySearchAddress::title() const {
	QString name = root.isDriveRoot() ? root.toString() : root.fileName();
	if (name.isEmpty()) {
		name = root.displayPath();
	}

	return QStringLiteral("search:%1").arg(name);
}
