#include "Content/DirectoryExplorerModule/models/directory_address.h"

#include <QDir>
#include <QFileInfo>
#include <QStringList>
#include <QUrl>

namespace {

bool isWindowsDrivePath(const QString& path) {
#ifdef Q_OS_WIN
	return path.size() >= 2 && path.at(0).isLetter() && path.at(1) == QLatin1Char(':')
		&& (path.size() == 2 || path.at(2) == QLatin1Char('/') || path.at(2) == QLatin1Char('\\'));
#else
	Q_UNUSED(path);
	return false;
#endif
}

QString withForwardSlashes(QString path) {
	path.replace(QLatin1Char('\\'), QLatin1Char('/'));
	return path;
}

/// Канонический локальный путь: без лишних слэшей, но корень диска
/// сохраняет завершающий слэш (`C:/`).
QString canonicalLocalPath(QString path) {
	path = withForwardSlashes(path.trimmed());
	if (isWindowsDrivePath(path) && path.size() == 2) {
		path += QLatin1Char('/');
	}

	path = QDir::cleanPath(path);
	if (isWindowsDrivePath(path) && path.size() == 3) {
		return path;
	}

	while (path.size() > 1 && path.endsWith(QLatin1Char('/'))) {
		path.chop(1);
	}

	return path;
}

/// Внутренний путь файлового адреса: `/C:/dir`, `/share/dir`, `/usr/share`.
QString urlPathFromLocal(QString localPath) {
	localPath = canonicalLocalPath(localPath);
	if (isWindowsDrivePath(localPath)) {
		return QLatin1Char('/') + localPath;
	}

	return localPath;
}

QString canonicalUrlPath(QString path) {
	path = withForwardSlashes(path);
	if (!path.startsWith(QLatin1Char('/'))) {
		path.prepend(QLatin1Char('/'));
	}

	QStringList parts;
	for (const auto& part : path.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
		if (part == QLatin1String(".")) {
			continue;
		}
		if (part == QLatin1String("..")) {
			if (!parts.isEmpty()) {
				parts.removeLast();
			}
			continue;
		}
		parts.append(part);
	}

	QString result = parts.isEmpty() ? QStringLiteral("/")
		: QLatin1Char('/') + parts.join(QLatin1Char('/'));
	if (result.size() == 3 && result.at(0) == QLatin1Char('/')
		&& result.at(2) == QLatin1Char(':')
		&& isWindowsDrivePath(result.mid(1) + QLatin1Char('/'))) {
		result += QLatin1Char('/');
	}

	return result;
}

std::optional<QString> joinInnerPath(const QString& base, const QString& relative) {
	QStringList parts;
	if (!relative.startsWith(QLatin1Char('/'))) {
		for (const auto& part : base.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
			parts.append(part);
		}
	}

	for (const auto& part : withForwardSlashes(relative).split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
		if (part == QLatin1String(".")) {
			continue;
		}
		if (part == QLatin1String("..")) {
			if (parts.isEmpty()) {
				return std::nullopt;
			}
			parts.removeLast();
			continue;
		}
		parts.append(part);
	}

	return parts.isEmpty() ? QString() : QLatin1Char('/') + parts.join(QLatin1Char('/'));
}

QString decodePercent(const QString& text) {
	if (!text.contains(QLatin1Char('%'))) {
		return text;
	}

	return QUrl::fromPercentEncoding(text.toUtf8());
}

} // namespace

DirectoryAddress::DirectoryAddress(Scheme scheme, QString authority, QString path,
	QString archive, QString innerPath)
	: _scheme(scheme)
	, _authority(std::move(authority))
	, _path(std::move(path))
	, _archive(std::move(archive))
	, _innerPath(std::move(innerPath))
	, _valid(true) {
}

std::optional<DirectoryAddress> DirectoryAddress::parse(const QString& text) {
	return parse(text, DirectoryAddress());
}

std::optional<DirectoryAddress> DirectoryAddress::parse(const QString& text,
	const DirectoryAddress& base) {
	const QString trimmed = text.trimmed();
	if (trimmed.isEmpty()) {
		return std::nullopt;
	}

	const int colon = trimmed.indexOf(QLatin1Char(':'));
	std::optional<Scheme> scheme;
	QString body;

	if (colon > 0) {
		scheme = schemeFromText(trimmed.left(colon));
		// Неизвестная схема с «//» — это чужой URL, а не относительный путь:
		// ftp://, ssh:// и т.п. не должны молча превращаться в локальный путь.
		if (!scheme && trimmed.mid(colon + 1).startsWith(QLatin1String("//"))
			&& !isWindowsDrivePath(trimmed)) {
			return std::nullopt;
		}
	}

	if (!scheme) {
		QString local = decodePercent(trimmed);
		if (local == QLatin1String("~") || local.startsWith(QLatin1String("~/"))) {
			local = QDir::homePath() + local.mid(1);
			return fromLocalPath(local);
		}

		// Относительный путь разрешается относительно базового адреса панели.
		const bool absolute = local.startsWith(QLatin1Char('/'))
			|| local.startsWith(QLatin1String("\\\\"))
			|| isWindowsDrivePath(local);
		if (!absolute && base.isValid()) {
			switch (base.scheme()) {
			case Scheme::File:
			case Scheme::Lan: {
				QString basePath = base.nativePath();
				if (!basePath.endsWith(QLatin1Char('/'))) {
					basePath += QLatin1Char('/');
				}
				const auto joined = fromLocalPath(basePath + local);
				if (base.scheme() == Scheme::Lan) {
					return DirectoryAddress(Scheme::Lan, base.authority(), joined.path());
				}
				return joined;
			}
			case Scheme::Zip: {
				const auto inner = joinInnerPath(base.innerPath(), local);
				if (!inner) {
					return std::nullopt;
				}
				return DirectoryAddress(Scheme::Zip, QString(), QString(), base.archivePath(), *inner);
			}
			case Scheme::Http:
			case Scheme::Https: {
				QString baseText = base.toString();
				if (!baseText.endsWith(QLatin1Char('/'))) {
					baseText += QLatin1Char('/');
				}
				const auto resolved = QUrl(baseText).resolved(QUrl(local));
				return parse(resolved.toString(), DirectoryAddress());
			}
			}
		}

		return fromLocalPath(local);
	}

	body = trimmed.mid(colon + 1);
	switch (*scheme) {
	case Scheme::File: {
		QString decoded = decodePercent(body);
		decoded = withForwardSlashes(decoded);
		if (decoded.isEmpty()) {
			return root();
		}

		if (decoded.startsWith(QLatin1String("//"))) {
			QString rest = decoded.mid(2);
			if (rest.startsWith(QLatin1Char('/'))) {
				// file:///C:/dir, file:///usr/share
				return DirectoryAddress(Scheme::File, QString(), canonicalUrlPath(rest));
			}

			const int slash = rest.indexOf(QLatin1Char('/'));
			const QString host = slash < 0 ? rest : rest.left(slash);
			QString path = slash < 0 ? QStringLiteral("/") : rest.mid(slash);
			if (host.isEmpty()) {
				return root();
			}

			// file://C:/dir — нестандартная, но привычная запись локального пути.
			if (host.size() == 2 && host.at(1) == QLatin1Char(':')) {
				return fromLocalPath(rest);
			}

			if (host.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0) {
				QString localPath = path;
				if (isWindowsDrivePath(localPath.mid(1) + QLatin1Char('/'))) {
					localPath.remove(0, 1);
				}
				return fromLocalPath(localPath);
			}

			return DirectoryAddress(Scheme::File, host,
				canonicalUrlPath(path));
		}

		return fromLocalPath(decoded);
	}
	case Scheme::Lan: {
		QString decoded = decodePercent(body);
		decoded = withForwardSlashes(decoded);
		if (!decoded.startsWith(QLatin1String("//"))) {
			return std::nullopt;
		}

		const QString rest = decoded.mid(2);
		const int slash = rest.indexOf(QLatin1Char('/'));
		const QString host = slash < 0 ? rest : rest.left(slash);
		if (host.isEmpty()) {
			return std::nullopt;
		}

		const QString path = slash < 0 ? QStringLiteral("/") : rest.mid(slash);
		return DirectoryAddress(Scheme::Lan, host, canonicalUrlPath(path));
	}
	case Scheme::Zip: {
		QString decoded = withForwardSlashes(decodePercent(body));
		const int bang = decoded.indexOf(QLatin1Char('!'));
		QString archiveText = bang < 0 ? decoded : decoded.left(bang);
		const QString innerText = bang < 0 ? QString() : decoded.mid(bang + 1);
		if (archiveText.isEmpty()) {
			return std::nullopt;
		}

		// zip://C:/a.zip и zip:///C:/a.zip — обе записи допустимы.
		if (archiveText.startsWith(QLatin1String("//"))) {
			archiveText.remove(0, 2);
			if (archiveText.startsWith(QLatin1Char('/'))
				&& isWindowsDrivePath(archiveText.mid(1) + QLatin1Char('/'))) {
				archiveText.remove(0, 1);
			}
		}

		DirectoryAddress archive;
		if (archiveText.startsWith(QLatin1String("file:"), Qt::CaseInsensitive)) {
			const auto parsed = parse(archiveText, DirectoryAddress());
			if (!parsed || parsed->scheme() != Scheme::File || parsed->nativePath().isEmpty()) {
				return std::nullopt;
			}
			archive = *parsed;
		}
		else if (archiveText.startsWith(QLatin1Char('/')) || archiveText.startsWith(QLatin1String("\\\\"))
			|| isWindowsDrivePath(archiveText) || archiveText.startsWith(QLatin1String("~"))) {
			archive = fromLocalPath(archiveText);
		}
		else if (base.isValid() && base.scheme() == Scheme::Zip) {
			const auto archiveDirectory = fromLocalPath(base.archivePath()).parent();
			const auto baseDirectory = archiveDirectory ? archiveDirectory->nativePath()
				: QDir::currentPath();
			archive = fromLocalPath(baseDirectory + QLatin1Char('/') + archiveText);
		}
		else if (base.isValid() && (base.scheme() == Scheme::File || base.scheme() == Scheme::Lan)) {
			archive = fromLocalPath(base.nativePath() + QLatin1Char('/') + archiveText);
		}
		else {
			archive = fromLocalPath(archiveText);
		}

		if (archive.nativePath().isEmpty()) {
			return std::nullopt;
		}

		const auto inner = joinInnerPath(QString(), innerText);
		if (!inner) {
			return std::nullopt;
		}

		return DirectoryAddress(Scheme::Zip, QString(), QString(),
			archive.nativePath(), *inner);
	}
	case Scheme::Http:
	case Scheme::Https: {
		QString decoded = decodePercent(body);
		if (!decoded.startsWith(QLatin1String("//"))) {
			return std::nullopt;
		}

		const QString rest = decoded.mid(2);
		const int slash = rest.indexOf(QLatin1Char('/'));
		const QString host = slash < 0 ? rest : rest.left(slash);
		if (host.isEmpty()) {
			return std::nullopt;
		}

		QString path = slash < 0 ? QStringLiteral("/") : rest.mid(slash);
		// Каталог не может содержать query/fragment: оставляем только путь.
		const int query = path.indexOf(QLatin1Char('?'));
		if (query >= 0) {
			path = path.left(query);
		}
		const int fragment = path.indexOf(QLatin1Char('#'));
		if (fragment >= 0) {
			path = path.left(fragment);
		}

		return DirectoryAddress(*scheme, host, canonicalUrlPath(path));
	}
	}

	return std::nullopt;
}

DirectoryAddress DirectoryAddress::home() {
	return fromLocalPath(QDir::homePath());
}

DirectoryAddress DirectoryAddress::root() {
	return DirectoryAddress(Scheme::File, QString(), QStringLiteral("/"));
}

DirectoryAddress DirectoryAddress::fromLocalPath(const QString& path) {
	QString local = path.trimmed();
	if (local.isEmpty()) {
		local = QDir::currentPath();
	}

	local = withForwardSlashes(local);
	// «/C:/dir» — запись диска после добавления корневого слэша.
	if (isWindowsDrivePath(local.mid(1) + QLatin1Char('/'))) {
		local.remove(0, 1);
	}

	if (local.startsWith(QLatin1String("//"))) {
		QString rest = local.mid(2);
		const int slash = rest.indexOf(QLatin1Char('/'));
		const QString host = slash < 0 ? rest : rest.left(slash);
		const QString remotePath = slash < 0 ? QStringLiteral("/") : rest.mid(slash);
		if (host.isEmpty()) {
			return root();
		}

		return DirectoryAddress(Scheme::File, host, canonicalUrlPath(remotePath));
	}

	if (!local.startsWith(QLatin1Char('/')) && !isWindowsDrivePath(local)) {
		local = QDir::current().absoluteFilePath(local);
	}

#ifdef Q_OS_WIN
	if (isWindowsDrivePath(local)) {
		local = canonicalLocalPath(local);
		return DirectoryAddress(Scheme::File, QString(), urlPathFromLocal(local));
	}

	if (local.startsWith(QLatin1Char('/'))) {
		// Абсолютный путь без диска — от корня текущего тома.
		const QString drive = QDir::current().absolutePath().left(2);
		local = canonicalLocalPath(drive + local);
		return DirectoryAddress(Scheme::File, QString(), urlPathFromLocal(local));
	}
#else
	if (local.startsWith(QLatin1Char('/'))) {
		local = canonicalLocalPath(local);
		return DirectoryAddress(Scheme::File, QString(), urlPathFromLocal(local));
	}
#endif

	local = canonicalLocalPath(local);
	return DirectoryAddress(Scheme::File, QString(), urlPathFromLocal(local));
}

QString DirectoryAddress::schemeText(Scheme scheme) {
	switch (scheme) {
	case Scheme::File:
		return QStringLiteral("file");
	case Scheme::Lan:
		return QStringLiteral("lan");
	case Scheme::Zip:
		return QStringLiteral("zip");
	case Scheme::Http:
		return QStringLiteral("http");
	case Scheme::Https:
		return QStringLiteral("https");
	}

	return QStringLiteral("file");
}

std::optional<DirectoryAddress::Scheme> DirectoryAddress::schemeFromText(const QString& scheme) {
	const auto text = scheme.trimmed().toLower();
	if (text == QLatin1String("file")) {
		return Scheme::File;
	}
	if (text == QLatin1String("lan") || text == QLatin1String("net")) {
		return Scheme::Lan;
	}
	if (text == QLatin1String("zip")) {
		return Scheme::Zip;
	}
	if (text == QLatin1String("http")) {
		return Scheme::Http;
	}
	if (text == QLatin1String("https")) {
		return Scheme::Https;
	}

	return std::nullopt;
}

bool DirectoryAddress::isValid() const {
	return _valid;
}

DirectoryAddress::Scheme DirectoryAddress::scheme() const {
	return _scheme;
}

QString DirectoryAddress::schemeName() const {
	return schemeText(_scheme);
}

QString DirectoryAddress::authority() const {
	return _authority;
}

QString DirectoryAddress::path() const {
	return _path;
}

QString DirectoryAddress::archivePath() const {
	return _archive;
}

QString DirectoryAddress::innerPath() const {
	return _innerPath;
}

QString DirectoryAddress::nativePath() const {
	switch (_scheme) {
	case Scheme::File:
		if (!_authority.isEmpty()) {
			return QStringLiteral("//") + _authority + _path;
		}

		if (_path == QLatin1String("/")) {
			// Корень списка дисков: у него нет локального пути.
			return {};
		}

		if (isWindowsDrivePath(_path.mid(1) + QLatin1Char('/'))) {
			return _path.mid(1);
		}

		return _path;
	case Scheme::Lan:
		return QStringLiteral("//") + _authority + _path;
	case Scheme::Zip:
	case Scheme::Http:
	case Scheme::Https:
		return {};
	}

	return {};
}

bool DirectoryAddress::isDriveRoot() const {
	return _scheme == Scheme::File && _authority.isEmpty() && _path == QLatin1String("/");
}

bool DirectoryAddress::isArchiveRoot() const {
	return _scheme == Scheme::Zip && _innerPath.isEmpty();
}

QString DirectoryAddress::fileName() const {
	switch (_scheme) {
	case Scheme::File:
	case Scheme::Lan:
	case Scheme::Http:
	case Scheme::Https: {
		QString path = _path;
		while (path.size() > 1 && path.endsWith(QLatin1Char('/'))) {
			path.chop(1);
		}
		if (path == QLatin1String("/")) {
			return {};
		}
		return path.mid(path.lastIndexOf(QLatin1Char('/')) + 1);
	}
	case Scheme::Zip:
		if (!_innerPath.isEmpty()) {
			return _innerPath.mid(_innerPath.lastIndexOf(QLatin1Char('/')) + 1);
		}
		return QFileInfo(_archive).fileName();
	}

	return {};
}

std::optional<DirectoryAddress> DirectoryAddress::parent() const {
	if (!_valid) {
		return std::nullopt;
	}

	switch (_scheme) {
	case Scheme::File: {
		if (_authority.isEmpty()) {
			if (_path == QLatin1String("/")) {
				return std::nullopt;
			}

			QString path = _path;
			while (path.size() > 1 && path.endsWith(QLatin1Char('/'))) {
				path.chop(1);
			}

			const int slash = path.lastIndexOf(QLatin1Char('/'));
			if (slash < 0) {
				return std::nullopt;
			}
			if (slash == 0) {
				return root();
			}

			QString parentPath = path.left(slash);
			if (parentPath.size() == 3 && parentPath.at(0) == QLatin1Char('/')
				&& parentPath.at(2) == QLatin1Char(':')) {
				parentPath += QLatin1Char('/');
			}
			return DirectoryAddress(Scheme::File, QString(), parentPath);
		}

		// UNC: выше общей папки не поднимаемся.
		QString path = _path;
		while (path.size() > 1 && path.endsWith(QLatin1Char('/'))) {
			path.chop(1);
		}
		const int slash = path.lastIndexOf(QLatin1Char('/'));
		if (slash <= 0) {
			return std::nullopt;
		}
		return DirectoryAddress(Scheme::File, _authority, path.left(slash));
	}
	case Scheme::Lan: {
		QString path = _path;
		while (path.size() > 1 && path.endsWith(QLatin1Char('/'))) {
			path.chop(1);
		}
		const int slash = path.lastIndexOf(QLatin1Char('/'));
		if (slash <= 0) {
			return std::nullopt;
		}
		return DirectoryAddress(Scheme::Lan, _authority, path.left(slash));
	}
	case Scheme::Zip: {
		if (_innerPath.isEmpty()) {
			return fromLocalPath(_archive).parent();
		}

		const int slash = _innerPath.lastIndexOf(QLatin1Char('/'));
		const QString parentInner = slash <= 0 ? QString() : _innerPath.left(slash);
		return DirectoryAddress(Scheme::Zip, QString(), QString(), _archive, parentInner);
	}
	case Scheme::Http:
	case Scheme::Https: {
		QString path = _path;
		while (path.size() > 1 && path.endsWith(QLatin1Char('/'))) {
			path.chop(1);
		}
		if (path == QLatin1String("/")) {
			return std::nullopt;
		}

		const int slash = path.lastIndexOf(QLatin1Char('/'));
		const QString parentPath = slash <= 0 ? QStringLiteral("/") : path.left(slash);
		return DirectoryAddress(_scheme, _authority, parentPath);
	}
	}

	return std::nullopt;
}

DirectoryAddress DirectoryAddress::child(const QString& name) const {
	if (!_valid || name.trimmed().isEmpty()) {
		return *this;
	}

	const QString relative = name.trimmed();
	if (relative == QLatin1String(".")) {
		return *this;
	}

	switch (_scheme) {
	case Scheme::File:
	case Scheme::Lan: {
		QString basePath = nativePath();
		if (!basePath.endsWith(QLatin1Char('/'))) {
			basePath += QLatin1Char('/');
		}
		const auto base = fromLocalPath(basePath + relative);
		if (_scheme == Scheme::Lan) {
			return DirectoryAddress(Scheme::Lan, _authority, base.path());
		}
		return base;
	}
	case Scheme::Zip: {
		const auto inner = joinInnerPath(_innerPath, relative);
		if (!inner) {
			return *this;
		}
		return DirectoryAddress(Scheme::Zip, QString(), QString(), _archive, *inner);
	}
	case Scheme::Http:
	case Scheme::Https: {
		QString baseText = toString();
		if (!baseText.endsWith(QLatin1Char('/'))) {
			baseText += QLatin1Char('/');
		}
		const auto resolved = QUrl(baseText).resolved(QUrl(relative));
		const auto parsed = parse(resolved.toString(), DirectoryAddress());
		return parsed.value_or(*this);
	}
	}

	return *this;
}

QString DirectoryAddress::toString() const {
	if (!_valid) {
		return {};
	}

	switch (_scheme) {
	case Scheme::File:
		if (!_authority.isEmpty()) {
			return QStringLiteral("file://") + _authority + _path;
		}
		if (_path == QLatin1String("/")) {
			return QStringLiteral("file:///");
		}
		return QStringLiteral("file://") + _path;
	case Scheme::Lan:
		return QStringLiteral("lan://") + _authority + _path;
	case Scheme::Zip:
		return QStringLiteral("zip://") + _archive + QLatin1Char('!')
			+ (_innerPath.isEmpty() ? QStringLiteral("/") : _innerPath);
	case Scheme::Http:
		return QStringLiteral("http://") + _authority + _path;
	case Scheme::Https:
		return QStringLiteral("https://") + _authority + _path;
	}

	return {};
}

QString DirectoryAddress::displayPath() const {
	if (!_valid) {
		return {};
	}

	switch (_scheme) {
	case Scheme::File:
	case Scheme::Lan:
		if (nativePath().isEmpty()) {
			return isDriveRoot() ? QStringLiteral("/") : QString();
		}
		return QDir::toNativeSeparators(nativePath());
	case Scheme::Zip: {
		const auto archive = QDir::toNativeSeparators(_archive);
		return _innerPath.isEmpty() ? archive + QStringLiteral("!/")
			: archive + QStringLiteral("!") + QDir::toNativeSeparators(_innerPath);
	}
	case Scheme::Http:
	case Scheme::Https:
		return toString();
	}

	return {};
}

bool DirectoryAddress::operator==(const DirectoryAddress& other) const {
	return _valid == other._valid
		&& _scheme == other._scheme
		&& _authority == other._authority
		&& _path == other._path
		&& _archive == other._archive
		&& _innerPath == other._innerPath;
}

bool DirectoryAddress::operator!=(const DirectoryAddress& other) const {
	return !(*this == other);
}
