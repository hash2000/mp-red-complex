#include "Content/DirectoryExplorerModule/services/sources/http_directory_source.h"

#include <QDateTime>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSet>
#include <QTimer>
#include <QUrl>

namespace {

constexpr int kRequestTimeoutMs = 15000;

struct HttpResult {
	int status = 0;
	QByteArray body;
	QString contentType;
	QDateTime lastModified;
	qint64 contentLength = -1;
	QString error;
};

QString urlText(const DirectoryAddress& address, bool directoryUrl) {
	QString text = address.toString();
	if (directoryUrl && !text.endsWith(QLatin1Char('/'))) {
		text += QLatin1Char('/');
	}
	return text;
}

HttpResult request(QNetworkAccessManager& manager, const QUrl& url, bool headOnly) {
	HttpResult result;

	QNetworkRequest request(url);
	request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	request.setTransferTimeout(kRequestTimeoutMs);
	request.setHeader(QNetworkRequest::UserAgentHeader,
		QStringLiteral("RedComplex DirectoryExplorer"));

	QNetworkReply* reply = headOnly ? manager.head(request) : manager.get(request);
	QEventLoop loop;
	QTimer timer;
	timer.setSingleShot(true);
	QObject::connect(&timer, &QTimer::timeout, &loop, [&] {
		result.error = QStringLiteral("Истекло время ожидания ответа: %1").arg(url.toString());
		reply->abort();
		loop.quit();
	});
	QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
	timer.start(kRequestTimeoutMs);
	loop.exec();

	if (result.error.isEmpty() && reply->error() != QNetworkReply::NoError) {
		result.error = QStringLiteral("Ошибка запроса «%1»: %2")
			.arg(url.toString(), reply->errorString());
	}

	const auto statusVariant = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
	result.status = statusVariant.isValid() ? statusVariant.toInt() : 0;
	result.contentType = reply->header(QNetworkRequest::ContentTypeHeader).toString();
	const auto lastModified = reply->header(QNetworkRequest::LastModifiedHeader);
	if (lastModified.isValid()) {
		result.lastModified = lastModified.toDateTime();
	}

	const auto length = reply->header(QNetworkRequest::ContentLengthHeader);
	if (length.isValid()) {
		result.contentLength = length.toLongLong();
	}

	if (!headOnly) {
		result.body = reply->readAll();
	}

	reply->deleteLater();
	return result;
}

QString decodeHtmlText(QString text) {
	text.replace(QRegularExpression(QStringLiteral("<[^>]*>")), QString());
	text.replace(QLatin1String("&nbsp;"), QStringLiteral(" "));
	text.replace(QLatin1String("&amp;"), QStringLiteral("&"));
	text.replace(QLatin1String("&lt;"), QStringLiteral("<"));
	text.replace(QLatin1String("&gt;"), QStringLiteral(">"));
	text.replace(QLatin1String("&quot;"), QStringLiteral("\""));
	text.replace(QLatin1String("&#39;"), QStringLiteral("'"));
	return text.simplified();
}

QString typeText(const QString& name) {
	const int dot = name.lastIndexOf(QLatin1Char('.'));
	if (dot <= 0 || dot == name.size() - 1) {
		return QStringLiteral("Файл");
	}

	return QStringLiteral("Файл .%1").arg(name.mid(dot + 1));
}

} // namespace

class HttpDirectorySource::Private {
public:
	Private() = default;

	std::unique_ptr<QNetworkAccessManager> manager;

	/// Менеджер HTTP создаётся при первом запросе: сервис может быть создан
	/// до появления QCoreApplication (например, в тестах без сети).
	QNetworkAccessManager* networkManager() {
		if (!manager) {
			manager = std::make_unique<QNetworkAccessManager>();
		}
		return manager.get();
	}

	DirectoryEntry makeEntry(const DirectoryAddress& directory, const QString& name,
		bool isDirectory, qint64 size = 0, const QDateTime& modified = {}) const {
		DirectoryEntry entry;
		entry.name = name;
		entry.address = directory.child(name);
		entry.isDirectory = isDirectory;
		entry.size = isDirectory ? 0 : size;
		entry.modified = modified;
		entry.type = isDirectory ? QStringLiteral("Папка") : typeText(name);
		entry.isHidden = name.startsWith(QLatin1Char('.'));
		QStringList attributes;
		if (isDirectory) {
			attributes.append(QStringLiteral("D"));
		}
		if (entry.isHidden) {
			attributes.append(QStringLiteral("H"));
		}
		entry.attributes = attributes;
		return entry;
	}
};

HttpDirectorySource::HttpDirectorySource()
	: d(std::make_unique<Private>()) {
}

HttpDirectorySource::~HttpDirectorySource() = default;

QString HttpDirectorySource::scheme() const {
	return QStringLiteral("http");
}

bool HttpDirectorySource::canHandle(const DirectoryAddress& address) const {
	return address.scheme() == DirectoryAddress::Scheme::Http
		|| address.scheme() == DirectoryAddress::Scheme::Https;
}

DirectoryEntryList HttpDirectorySource::list(const DirectoryAddress& directory,
	QString& error) const {
	error.clear();

	const QUrl url(urlText(directory, true));
	if (!url.isValid()) {
		error = QStringLiteral("Некорректный адрес web-каталога: %1")
			.arg(directory.toString());
		return {};
	}

	const auto response = request(*d->networkManager(), url, false);
	if (!response.error.isEmpty()) {
		error = response.error;
		return {};
	}
	if (response.status != 200) {
		error = QStringLiteral("Сервер вернул %1 для %2")
			.arg(response.status)
			.arg(url.toString());
		return {};
	}

	const QString html = QString::fromUtf8(response.body);
	static const QRegularExpression linkExpression(
		QStringLiteral("<a\\s+[^>]*href\\s*=\\s*[\"']([^\"']+)[\"'][^>]*>(.*?)</a>"),
		QRegularExpression::CaseInsensitiveOption
			| QRegularExpression::DotMatchesEverythingOption);

	DirectoryEntryList entries;
	QSet<QString> seen;

	auto matches = linkExpression.globalMatch(html);
	while (matches.hasNext()) {
		const auto match = matches.next();
		const QString href = match.captured(1).trimmed();
		if (href.isEmpty() || href.startsWith(QLatin1Char('#'))
			|| href.startsWith(QLatin1String("javascript:"), Qt::CaseInsensitive)
			|| href.startsWith(QLatin1String("mailto:"), Qt::CaseInsensitive)) {
			continue;
		}

		const QUrl resolved = url.resolved(QUrl(href));
		if (!resolved.isValid() || resolved.scheme() != url.scheme()
			|| resolved.host() != url.host() || resolved.port() != url.port()) {
			continue;
		}

		// Ссылка должна оставаться внутри текущего каталога.
		QString basePath = url.path();
		if (!basePath.endsWith(QLatin1Char('/'))) {
			basePath += QLatin1Char('/');
		}
		QString targetPath = resolved.path();
		if (!targetPath.startsWith(basePath)) {
			continue;
		}

		QString relative = targetPath.mid(basePath.size());
		if (relative.isEmpty()) {
			continue;
		}

		bool isDirectory = relative.endsWith(QLatin1Char('/'));
		const auto text = decodeHtmlText(match.captured(2));
		if (!isDirectory && text.startsWith(QLatin1String("[DIR]"))) {
			isDirectory = true;
		}

		while (relative.endsWith(QLatin1Char('/'))) {
			relative.chop(1);
		}

		// Вложенные ссылки сворачиваются до первого компонента: так в списке
		// остаются только элементы текущего уровня.
		const int slash = relative.indexOf(QLatin1Char('/'));
		if (slash >= 0) {
			isDirectory = true;
			relative = relative.left(slash);
		}

		if (relative.isEmpty() || relative == QLatin1String("..")
			|| relative == QLatin1String(".")) {
			continue;
		}

		const auto name = QUrl::fromPercentEncoding(relative.toUtf8());
		if (name.isEmpty() || seen.contains(name)) {
			continue;
		}

		seen.insert(name);
		entries.append(d->makeEntry(directory, name, isDirectory));
	}

	if (entries.isEmpty()) {
		// Пустой список без ссылок — вероятно, сервер отдал не индекс каталога.
		error = QStringLiteral("Не удалось прочитать список каталога: %1")
			.arg(directory.toString());
	}

	return entries;
}

std::optional<DirectoryEntry> HttpDirectorySource::stat(const DirectoryAddress& address,
	QString& error) const {
	error.clear();

	const bool isDirectory = address.path() == QLatin1String("/")
		|| address.path().endsWith(QLatin1Char('/'));
	if (isDirectory) {
		DirectoryEntry entry = d->makeEntry(address.parent().value_or(address),
			address.fileName().isEmpty() ? address.authority() : address.fileName(), true);
		entry.address = address;
		return entry;
	}

	const auto response = request(*d->networkManager(), QUrl(address.toString()), true);
	if (!response.error.isEmpty()) {
		error = response.error;
		return std::nullopt;
	}

	if (response.status == 404 || response.status == 410) {
		error = QStringLiteral("Элемент не найден: %1").arg(address.toString());
		return std::nullopt;
	}

	if (response.status < 200 || response.status >= 400) {
		error = QStringLiteral("Сервер вернул %1 для %2")
			.arg(response.status)
			.arg(address.toString());
		return std::nullopt;
	}

	DirectoryEntry entry = d->makeEntry(address.parent().value_or(address),
		address.fileName(), false, response.contentLength, response.lastModified);
	entry.address = address;
	return entry;
}

QByteArray HttpDirectorySource::readFile(const DirectoryAddress& file, QString& error) const {
	error.clear();

	const auto response = request(*d->networkManager(), QUrl(file.toString()), false);
	if (!response.error.isEmpty()) {
		error = response.error;
		return {};
	}

	if (response.status != 200) {
		error = QStringLiteral("Сервер вернул %1 для %2")
			.arg(response.status)
			.arg(file.toString());
		return {};
	}

	return response.body;
}

bool HttpDirectorySource::writeFile(const DirectoryAddress& file, const QByteArray& data,
	QString& error) {
	Q_UNUSED(file);
	Q_UNUSED(data);
	error = QStringLiteral("Web-каталог открыт только для чтения");
	return false;
}

bool HttpDirectorySource::createDirectory(const DirectoryAddress& directory, QString& error) {
	Q_UNUSED(directory);
	error = QStringLiteral("Web-каталог открыт только для чтения");
	return false;
}

bool HttpDirectorySource::remove(const DirectoryAddress& address, QString& error) {
	Q_UNUSED(address);
	error = QStringLiteral("Web-каталог открыт только для чтения");
	return false;
}

bool HttpDirectorySource::rename(const DirectoryAddress& address, const QString& newName,
	QString& error) {
	Q_UNUSED(address);
	Q_UNUSED(newName);
	error = QStringLiteral("Web-каталог открыт только для чтения");
	return false;
}

bool HttpDirectorySource::isWritable(const DirectoryAddress& directory) const {
	Q_UNUSED(directory);
	return false;
}
