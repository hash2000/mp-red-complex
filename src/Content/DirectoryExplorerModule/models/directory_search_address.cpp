#include "Content/DirectoryExplorerModule/models/directory_search_address.h"

#include <QStringList>
#include <QUrl>

namespace {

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

} // namespace

std::optional<DirectorySearchAddress> DirectorySearchAddress::parse(
	const QString& text, const DirectoryAddress& base) {
	const QString prefix = QStringLiteral("search://");
	if (!text.startsWith(prefix, Qt::CaseInsensitive)) {
		return std::nullopt;
	}

	const QString body = text.mid(prefix.size());
	const auto parts = body.split(QLatin1Char('|'));
	if (parts.isEmpty()) {
		return std::nullopt;
	}

	DirectorySearchAddress result;
	// По умолчанию повторяются настройки поиска: по имени, без содержимого,
	// без рекурсии, файлы и каталоги.
	result.query.byName = true;
	result.query.byContents = false;
	result.query.recursive = false;
	result.query.byFiles = true;
	result.query.byDirectories = true;

	const QString rootText = QUrl::fromPercentEncoding(parts.at(0).toUtf8());
	const auto root = DirectoryAddress::parse(rootText, base);
	if (!root) {
		return std::nullopt;
	}
	result.root = *root;

	if (parts.size() > 1) {
		result.query.text = QUrl::fromPercentEncoding(parts.at(1).toUtf8());
	}

	if (parts.size() > 2) {
		for (const auto& raw : parts.at(2).split(QLatin1Char(';'),
			Qt::SkipEmptyParts)) {
			const int separator = raw.indexOf(QLatin1Char('='));
			if (separator <= 0) {
				continue;
			}

			const QString key = raw.left(separator).trimmed();
			const QString value = raw.mid(separator + 1).trimmed();
			const bool flag = value != QLatin1String("0");
			if (key == QLatin1String("name")) {
				result.query.byName = flag;
			}
			else if (key == QLatin1String("contents")) {
				result.query.byContents = flag;
			}
			else if (key == QLatin1String("pattern")) {
				result.query.pattern = value == QLatin1String("regex")
					? DirectorySearchPattern::Regex
					: (value == QLatin1String("simplified")
						? DirectorySearchPattern::Simplified
						: DirectorySearchPattern::Plain);
			}
			else if (key == QLatin1String("case")) {
				result.query.caseSensitive = flag;
			}
			else if (key == QLatin1String("recursive")) {
				result.query.recursive = flag;
			}
			else if (key == QLatin1String("files")) {
				result.query.byFiles = flag;
			}
			else if (key == QLatin1String("dirs")) {
				result.query.byDirectories = flag;
			}
		}
	}

	return result;
}

QString DirectorySearchAddress::toString() const {
	QStringList parameters;
	parameters.append(QStringLiteral("name=%1").arg(query.byName ? 1 : 0));
	parameters.append(QStringLiteral("contents=%1").arg(query.byContents ? 1 : 0));
	parameters.append(QStringLiteral("pattern=%1").arg(patternText(query.pattern)));
	parameters.append(QStringLiteral("case=%1").arg(query.caseSensitive ? 1 : 0));
	parameters.append(QStringLiteral("recursive=%1").arg(query.recursive ? 1 : 0));
	parameters.append(QStringLiteral("files=%1").arg(query.byFiles ? 1 : 0));
	parameters.append(QStringLiteral("dirs=%1").arg(query.byDirectories ? 1 : 0));

	return QStringLiteral("search://%1|%2|%3")
		.arg(QString::fromUtf8(QUrl::toPercentEncoding(root.toString())),
			QString::fromUtf8(QUrl::toPercentEncoding(query.text)),
			parameters.join(QLatin1Char(';')));
}

QString DirectorySearchAddress::display() const {
	// В поле ввода пишутся только параметры, отличные от значений по
	// умолчанию: короткий адрес `каталог|запрос` остаётся коротким.
	QStringList parameters;
	if (!query.byName) {
		parameters.append(QStringLiteral("name=0"));
	}
	if (query.byContents) {
		parameters.append(QStringLiteral("contents=1"));
	}
	if (query.pattern != DirectorySearchPattern::Plain) {
		parameters.append(QStringLiteral("pattern=%1").arg(patternText(query.pattern)));
	}
	if (query.caseSensitive) {
		parameters.append(QStringLiteral("case=1"));
	}
	if (query.recursive) {
		parameters.append(QStringLiteral("recursive=1"));
	}
	if (!query.byFiles) {
		parameters.append(QStringLiteral("files=0"));
	}
	if (!query.byDirectories) {
		parameters.append(QStringLiteral("dirs=0"));
	}

	QString result = QStringLiteral("%1|%2").arg(root.nativePath(), query.text);
	if (!parameters.isEmpty()) {
		result += QStringLiteral("|%1").arg(parameters.join(QLatin1Char(';')));
	}

	return result;
}

QString DirectorySearchAddress::title() const {
	QString name = root.isDriveRoot() ? root.toString() : root.fileName();
	if (name.isEmpty()) {
		name = root.displayPath();
	}

	return QStringLiteral("search:%1").arg(name);
}
