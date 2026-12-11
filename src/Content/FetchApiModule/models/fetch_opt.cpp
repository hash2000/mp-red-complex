#include "Content/FetchApiModule/models/fetch_opt.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkRequest>
#include <QSslConfiguration>
#include <QStringList>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>

namespace {

const QString kContentTypeHeader = QStringLiteral("Content-Type");
const QString kDefaultContentType = QStringLiteral("text/plain; charset=utf-8");
const QString kJsonContentType = QStringLiteral("application/json");

/// Значение тайм-аута по умолчанию: модель его не задавала.
constexpr int kTimeoutNotSet = -1;

/// Адрес запроса: без схемы подставляется https, иначе строка читается как URL.
QUrl parseLocation(const QString& value) {
	QString location = value.trimmed();
	if (location.isEmpty()) {
		return {};
	}

	if (!location.contains(QStringLiteral("://"))) {
		location.prepend(QStringLiteral("https://"));
	}

	return QUrl::fromUserInput(location);
}

bool looksLikeJson(const QByteArray& body) {
	const auto trimmed = body.trimmed();
	if (!trimmed.startsWith('{') && !trimmed.startsWith('[')) {
		return false;
	}

	QJsonParseError error;
	QJsonDocument::fromJson(trimmed, &error);
	return error.error == QJsonParseError::NoError;
}

/// Карта «имя → значение» как JSON-объект.
QJsonObject keyValuesJson(const FetchApiKeyValues& values) {
	QJsonObject result;
	for (const auto& [name, value] : values) {
		result.insert(name, value);
	}
	return result;
}

/// Пары в виде application/x-www-form-urlencoded: `a=1&b=2` с процентным
/// кодированием значений (пробел — `%20`).
QByteArray urlEncodedBody(const FetchApiKeyValues& values) {
	QUrlQuery query;
	for (const auto& [name, value] : values) {
		query.addQueryItem(name, value);
	}

	return query.toString(QUrl::FullyEncoded).toUtf8();
}

/// Экранирование значения внутри заголовка Content-Disposition.
QString quotedMultipartValue(QString value) {
	value.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
	value.replace(QLatin1Char('"'), QStringLiteral("\\\""));
	return value;
}

/// Тело multipart/form-data с текстовыми полями. Файлы не поддерживаются:
/// значение поля — обычный текст. Граница приходит от модели, поэтому
/// заголовок Content-Type и тело всегда согласованы.
QByteArray multipartBody(const FetchApiKeyValues& values, const QByteArray& boundary) {
	QByteArray result;
	const auto separator = QByteArrayLiteral("--") + boundary + QByteArrayLiteral("\r\n");
	const auto closing = QByteArrayLiteral("--") + boundary + QByteArrayLiteral("--\r\n");

	for (const auto& [name, value] : values) {
		result += separator;
		result += "Content-Disposition: form-data; name=\""
			+ quotedMultipartValue(name).toUtf8() + "\"\r\n\r\n";
		result += value.toUtf8();
		result += "\r\n";
	}

	result += closing;
	return result;
}

} // namespace

class FetchApiOpt::Private {
public:
	QString location;
	FetchApiMethod method = FetchApiMethod::Get;
	FetchApiBodyMode bodyMode = FetchApiBodyMode::Json;
	QByteArray body;
	FetchApiKeyValues formParameters;
	FetchApiKeyValues multipartParameters;
	/// Граница multipart фиксируется на время жизни модели: заголовок
	/// Content-Type и тело запроса должны совпадать.
	QByteArray multipartBoundary = QByteArrayLiteral("----RedComplexBoundary")
		+ QUuid::createUuid().toString(QUuid::WithoutBraces).toLatin1();
	FetchApiKeyValues parameters;
	FetchApiKeyValues headers;
	FetchApiSslPolicy sslPolicy = FetchApiSslPolicy::Strict;
	FetchApiHandlerType handler = FetchApiHandlerType::Rest;
	QList<QSslCertificate> customCa;
	int timeoutMs = kTimeoutNotSet;
	int connectionTimeoutMs = kTimeoutNotSet;
	bool verbose = false;
};

FetchApiOpt::FetchApiOpt()
	: d(std::make_unique<Private>()) {
}

FetchApiOpt::FetchApiOpt(const QString& location)
	: d(std::make_unique<Private>()) {
	d->location = location;
}

FetchApiOpt::FetchApiOpt(const QString& location, const FetchApiKeyValues& parameters,
	const FetchApiKeyValues& headers)
	: d(std::make_unique<Private>()) {
	d->location = location;
	d->parameters = parameters;
	d->headers = headers;
}

FetchApiOpt::FetchApiOpt(const FetchApiOpt& other)
	: d(std::make_unique<Private>(*other.d)) {
}

FetchApiOpt& FetchApiOpt::operator=(const FetchApiOpt& other) {
	if (this != &other) {
		d = std::make_unique<Private>(*other.d);
	}
	return *this;
}

FetchApiOpt::FetchApiOpt(FetchApiOpt&& other) noexcept = default;

FetchApiOpt& FetchApiOpt::operator=(FetchApiOpt&& other) noexcept = default;

FetchApiOpt::~FetchApiOpt() = default;

bool FetchApiOpt::isValid() const {
	const auto url = parseLocation(d->location);
	return url.isValid() && !url.host().isEmpty();
}

QString FetchApiOpt::describe() const {
	const auto method = QString::fromLatin1(httpMethodName());
	if (d->location.trimmed().isEmpty()) {
		return method;
	}

	return QStringLiteral("%1 %2").arg(method, d->location.trimmed());
}

QString FetchApiOpt::location() const {
	return d->location;
}

void FetchApiOpt::setLocation(const QString& value) {
	d->location = value;
}

FetchApiMethod FetchApiOpt::method() const {
	return d->method;
}

void FetchApiOpt::setMethod(FetchApiMethod value) {
	d->method = value;
}

bool FetchApiOpt::setMethod(const QString& value) {
	const auto parsed = From<FetchApiMethod>::from(value);
	if (!parsed) {
		return false;
	}

	d->method = *parsed;
	return true;
}

QByteArray FetchApiOpt::httpMethodName() const {
	return Format<FetchApiMethod>::format(d->method).toLatin1();
}

FetchApiBodyMode FetchApiOpt::bodyMode() const {
	return d->bodyMode;
}

void FetchApiOpt::setBodyMode(FetchApiBodyMode value) {
	d->bodyMode = value;
}

bool FetchApiOpt::setBodyMode(const QString& value) {
	const auto parsed = From<FetchApiBodyMode>::from(value);
	if (!parsed) {
		return false;
	}

	d->bodyMode = *parsed;
	return true;
}

const QByteArray& FetchApiOpt::body() const {
	return d->body;
}

void FetchApiOpt::setBody(const QByteArray& value) {
	d->body = value;
}

void FetchApiOpt::setBodyText(const QString& value) {
	d->body = value.toUtf8();
}

const FetchApiKeyValues& FetchApiOpt::formParameters() const {
	return d->formParameters;
}

void FetchApiOpt::setFormParameters(const FetchApiKeyValues& value) {
	d->formParameters = value;
}

void FetchApiOpt::setFormParametersFormatted(const QString& value) {
	d->formParameters = FetchApiFormat::parseKeyValues(value);
}

const FetchApiKeyValues& FetchApiOpt::multipartParameters() const {
	return d->multipartParameters;
}

void FetchApiOpt::setMultipartParameters(const FetchApiKeyValues& value) {
	d->multipartParameters = value;
}

void FetchApiOpt::setMultipartParametersFormatted(const QString& value) {
	d->multipartParameters = FetchApiFormat::parseKeyValues(value);
}

QByteArray FetchApiOpt::requestBody() const {
	switch (d->bodyMode) {
	case FetchApiBodyMode::None:
		return {};
	case FetchApiBodyMode::Json:
		return d->body;
	case FetchApiBodyMode::UrlEncoded:
		return urlEncodedBody(d->formParameters);
	case FetchApiBodyMode::Multipart:
		return multipartBody(d->multipartParameters, d->multipartBoundary);
	}

	return {};
}

const FetchApiKeyValues& FetchApiOpt::parameters() const {
	return d->parameters;
}

void FetchApiOpt::setParameters(const FetchApiKeyValues& value) {
	d->parameters = value;
}

void FetchApiOpt::setParametersFormatted(const QString& value) {
	d->parameters = FetchApiFormat::parseKeyValues(value);
}

void FetchApiOpt::addParameter(const QString& name, const QString& value) {
	if (name.trimmed().isEmpty()) {
		return;
	}

	d->parameters[name.trimmed()] = value;
}

const FetchApiKeyValues& FetchApiOpt::headers() const {
	return d->headers;
}

void FetchApiOpt::setHeaders(const FetchApiKeyValues& value) {
	d->headers = value;
}

void FetchApiOpt::setHeadersFormatted(const QString& value) {
	d->headers = FetchApiFormat::parseKeyValues(value);
}

void FetchApiOpt::addHeader(const QString& name, const QString& value) {
	if (name.trimmed().isEmpty()) {
		return;
	}

	d->headers[name.trimmed()] = value;
}

bool FetchApiOpt::hasHeader(const QString& name) const {
	for (const auto& [header, value] : d->headers) {
		Q_UNUSED(value);
		if (header.compare(name, Qt::CaseInsensitive) == 0) {
			return true;
		}
	}

	return false;
}

FetchApiSslPolicy FetchApiOpt::sslPolicy() const {
	return d->sslPolicy;
}

void FetchApiOpt::setSslPolicy(FetchApiSslPolicy value) {
	d->sslPolicy = value;
}

bool FetchApiOpt::setSslPolicy(const QString& value) {
	const auto parsed = From<FetchApiSslPolicy>::from(value);
	if (!parsed) {
		return false;
	}

	d->sslPolicy = *parsed;
	return true;
}

const QList<QSslCertificate>& FetchApiOpt::customCaCertificates() const {
	return d->customCa;
}

void FetchApiOpt::setCustomCaCertificates(const QList<QSslCertificate>& value) {
	d->customCa = value;
}

bool FetchApiOpt::loadCustomCa(const QByteArray& data, QString* error) {
	if (data.isEmpty()) {
		if (error) {
			*error = QStringLiteral("Пустые данные CA-сертификата");
		}
		return false;
	}

	auto certificates = QSslCertificate::fromData(data, QSsl::Pem);
	if (certificates.isEmpty()) {
		certificates = QSslCertificate::fromData(data, QSsl::Der);
	}

	if (certificates.isEmpty()) {
		if (error) {
			*error = QStringLiteral("CA-сертификат не распознан (ожидается PEM или DER)");
		}
		return false;
	}

	d->customCa = certificates;
	return true;
}

bool FetchApiOpt::loadCustomCaFromFile(const QString& path, QString* error) {
	if (path.trimmed().isEmpty()) {
		if (error) {
			*error = QStringLiteral("Не задан файл CA-сертификата");
		}
		return false;
	}

	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		if (error) {
			*error = QStringLiteral("Не удалось прочитать файл CA-сертификата «%1»: %2")
				.arg(path, file.errorString());
		}
		return false;
	}

	return loadCustomCa(file.readAll(), error);
}

FetchApiHandlerType FetchApiOpt::handler() const {
	return d->handler;
}

void FetchApiOpt::setHandler(FetchApiHandlerType value) {
	d->handler = value;
}

bool FetchApiOpt::setHandler(const QString& value) {
	const auto parsed = From<FetchApiHandlerType>::from(value);
	if (!parsed) {
		return false;
	}

	d->handler = *parsed;
	return true;
}

int FetchApiOpt::timeoutMs() const {
	return d->timeoutMs;
}

void FetchApiOpt::setTimeoutMs(int value) {
	d->timeoutMs = value;
}

int FetchApiOpt::connectionTimeoutMs() const {
	return d->connectionTimeoutMs;
}

void FetchApiOpt::setConnectionTimeoutMs(int value) {
	d->connectionTimeoutMs = value;
}

bool FetchApiOpt::verbose() const {
	return d->verbose;
}

void FetchApiOpt::setVerbose(bool value) {
	d->verbose = value;
}

QString FetchApiOpt::requestJson() const {
	const auto request = this->request();

	QJsonObject result;
	result.insert(QStringLiteral("method"), QString::fromLatin1(httpMethodName()));
	result.insert(QStringLiteral("location"), d->location.trimmed());
	result.insert(QStringLiteral("url"), request.url().toString());
	result.insert(QStringLiteral("headers"), keyValuesJson(d->headers));
	result.insert(QStringLiteral("params"), keyValuesJson(d->parameters));
	result.insert(QStringLiteral("body-mode"),
		Format<FetchApiBodyMode>::format(d->bodyMode));
	result.insert(QStringLiteral("body"), QString::fromUtf8(requestBody()));
	result.insert(QStringLiteral("body-form"), keyValuesJson(d->formParameters));
	result.insert(QStringLiteral("body-multipart"),
		keyValuesJson(d->multipartParameters));
	result.insert(QStringLiteral("handler"),
		Format<FetchApiHandlerType>::format(d->handler));
	result.insert(QStringLiteral("ssl-policy"),
		Format<FetchApiSslPolicy>::format(d->sslPolicy));
	result.insert(QStringLiteral("timeout-ms"), d->timeoutMs);
	result.insert(QStringLiteral("connection-timeout-ms"), d->connectionTimeoutMs);
	result.insert(QStringLiteral("verbose"), d->verbose);

	return QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));
}

QString FetchApiOpt::describeRequest() const {
	const auto request = this->request();

	QStringList lines;
	lines << QStringLiteral("%1 %2").arg(QString::fromLatin1(httpMethodName()),
		request.url().toString());

	const auto headers = request.headers();
	for (qsizetype i = 0; i < headers.size(); i++) {
		lines << QStringLiteral("%1: %2")
			.arg(QString::fromLatin1(headers.nameAt(i)),
				QString::fromUtf8(headers.valueAt(i)));
	}

	const auto body = requestBody();
	if (!body.isEmpty()) {
		lines << QString();
		lines << QString::fromUtf8(body);
	}

	return lines.join(QLatin1Char('\n'));
}

QNetworkRequest FetchApiOpt::request() const {
	const auto url = parseLocation(d->location);
	QUrl requestUrl = url;
	QUrlQuery query(requestUrl);
	for (const auto& [name, value] : d->parameters) {
		query.addQueryItem(name, value);
	}
	requestUrl.setQuery(query);

	QNetworkRequest request(requestUrl);
	for (const auto& [name, value] : d->headers) {
		request.setRawHeader(name.toUtf8(), value.toUtf8());
	}

	// Content-Type задаёт выбранный режим тела. Для JSON он уточняется по
	// содержимому (как раньше), для multipart добавляется граница.
	const auto body = requestBody();
	if (!body.isEmpty() && !hasHeader(kContentTypeHeader)) {
		QString contentType = bodyModeContentType(d->bodyMode);
		if (d->bodyMode == FetchApiBodyMode::Json && !looksLikeJson(d->body)) {
			contentType = kDefaultContentType;
		}
		else if (d->bodyMode == FetchApiBodyMode::Multipart) {
			contentType += QStringLiteral("; boundary=%1")
				.arg(QString::fromLatin1(d->multipartBoundary));
		}

		request.setHeader(QNetworkRequest::ContentTypeHeader, contentType);
	}

	// Политика TrustCustomCa: доверяем только переданным сертификатам.
	if (d->sslPolicy == FetchApiSslPolicy::TrustCustomCa && !d->customCa.isEmpty()) {
		auto configuration = request.sslConfiguration();
		configuration.setCaCertificates(d->customCa);
		request.setSslConfiguration(configuration);
	}

	// Тайм-аут ответа: -1 — не задан (действует умолчание сервиса),
	// 0 — бесконечно (явное отключение тайм-аута).
	if (d->timeoutMs != kTimeoutNotSet) {
		request.setTransferTimeout(std::chrono::milliseconds(d->timeoutMs));
	}

	return request;
}
