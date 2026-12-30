#pragma once
#include "Libs/Base/format.h"
#include "Libs/Base/from.h"

#include <QByteArray>
#include <QHttpHeaders>
#include <QString>
#include <QStringList>

#include <map>
#include <optional>

/// HTTP-метод REST-запроса. Значение по умолчанию — GET: у модели не может
/// быть «неинициализированного» метода.
enum class FetchApiMethod {
	Get,
	Post,
	Put,
	Delete,
	Patch,
	Head,
};

template <> struct Format<FetchApiMethod> {
	static QString format(const FetchApiMethod& value) {
		switch (value) {
		case FetchApiMethod::Get: return QStringLiteral("GET");
		case FetchApiMethod::Post: return QStringLiteral("POST");
		case FetchApiMethod::Put: return QStringLiteral("PUT");
		case FetchApiMethod::Delete: return QStringLiteral("DELETE");
		case FetchApiMethod::Patch: return QStringLiteral("PATCH");
		case FetchApiMethod::Head: return QStringLiteral("HEAD");
		}
		return QStringLiteral("GET");
	}
};

template <> struct From<FetchApiMethod> {
	static std::optional<FetchApiMethod> from(const QString& value) {
		const auto normalized = value.trimmed().toLower();
		if (normalized == "get") return FetchApiMethod::Get;
		if (normalized == "post") return FetchApiMethod::Post;
		if (normalized == "put") return FetchApiMethod::Put;
		if (normalized == "delete") return FetchApiMethod::Delete;
		if (normalized == "patch") return FetchApiMethod::Patch;
		if (normalized == "head") return FetchApiMethod::Head;
		return std::nullopt;
	}
};

/// Режим отправки тела запроса.
///
/// None — тело не отправляется; Json — тело в переменной `body`;
/// UrlEncoded — пары `body-form` кодируются как
/// application/x-www-form-urlencoded; Multipart — пары `body-multipart`
/// отправляются как multipart/form-data. У каждого режима своя переменная,
/// поэтому переключение режима не стирает данные остальных.
enum class FetchApiBodyMode {
	None,
	Json,
	UrlEncoded,
	Multipart,
};

template <> struct Format<FetchApiBodyMode> {
	static QString format(const FetchApiBodyMode& value) {
		switch (value) {
		case FetchApiBodyMode::None: return QStringLiteral("none");
		case FetchApiBodyMode::Json: return QStringLiteral("json");
		case FetchApiBodyMode::UrlEncoded: return QStringLiteral("urlencoded");
		case FetchApiBodyMode::Multipart: return QStringLiteral("multipart");
		}
		return QStringLiteral("json");
	}
};

template <> struct From<FetchApiBodyMode> {
	static std::optional<FetchApiBodyMode> from(const QString& value) {
		const auto normalized = value.trimmed().toLower();
		if (normalized.isEmpty() || normalized == "json"
			|| normalized == "application/json") {
			return FetchApiBodyMode::Json;
		}
		if (normalized == "none" || normalized == "off" || normalized == "no-body") {
			return FetchApiBodyMode::None;
		}
		if (normalized == "urlencoded" || normalized == "form"
			|| normalized == "application/x-www-form-urlencoded") {
			return FetchApiBodyMode::UrlEncoded;
		}
		if (normalized == "multipart" || normalized == "form-data"
			|| normalized == "multipart/form-data") {
			return FetchApiBodyMode::Multipart;
		}
		return std::nullopt;
	}
};

/// Mime-тип, который режим тела задаёт по умолчанию. Пустая строка — заголовок
/// Content-Type не добавляется.
QString bodyModeContentType(FetchApiBodyMode mode);

/// Тип обработчика запроса. Сейчас реализован только REST; остальные виды
/// (gRPC и т. п.) добавляются новым значением и ветками в сервисе.
enum class FetchApiHandlerType {
	Rest,
};

template <> struct Format<FetchApiHandlerType> {
	static QString format(const FetchApiHandlerType& value) {
		switch (value) {
		case FetchApiHandlerType::Rest: return QStringLiteral("rest");
		}
		return QStringLiteral("rest");
	}
};

template <> struct From<FetchApiHandlerType> {
	static std::optional<FetchApiHandlerType> from(const QString& value) {
		const auto normalized = value.trimmed().toLower();
		if (normalized.isEmpty() || normalized == "rest" || normalized == "http") {
			return FetchApiHandlerType::Rest;
		}
		return std::nullopt;
	}
};

/// Политика обработки ошибок TLS.
/// Strict — любой сбой проверки сертификата прерывает запрос;
/// TrustCustomCa — доверяем только перечисленным сертификатам (CA);
/// IgnoreErrors — проверка ошибок TLS отключена.
enum class FetchApiSslPolicy {
	Strict,
	TrustCustomCa,
	IgnoreErrors,
};

template <> struct Format<FetchApiSslPolicy> {
	static QString format(const FetchApiSslPolicy& value) {
		switch (value) {
		case FetchApiSslPolicy::Strict: return QStringLiteral("strict");
		case FetchApiSslPolicy::TrustCustomCa: return QStringLiteral("trust-custom-ca");
		case FetchApiSslPolicy::IgnoreErrors: return QStringLiteral("ignore-errors");
		}
		return QStringLiteral("strict");
	}
};

template <> struct From<FetchApiSslPolicy> {
	static std::optional<FetchApiSslPolicy> from(const QString& value) {
		QString normalized = value.trimmed().toLower();
		normalized.replace('_', '-');

		if (normalized.isEmpty() || normalized == "strict") {
			return FetchApiSslPolicy::Strict;
		}
		if (normalized == "trust-custom-ca" || normalized == "trustcustomca"
			|| normalized == "custom-ca" || normalized == "trust") {
			return FetchApiSslPolicy::TrustCustomCa;
		}
		if (normalized == "ignore-errors" || normalized == "ignore"
			|| normalized == "insecure") {
			return FetchApiSslPolicy::IgnoreErrors;
		}
		return std::nullopt;
	}
};

/// Пары «имя → значение»: заголовки запроса и query-параметры.
using FetchApiKeyValues = std::map<QString, QString>;

/// Имена переменных контекста и событие модуля. Документ, команда и
/// результат пишут/читают только эти имена.
namespace FetchApiVariables {
	/// Входные параметры запроса.
	/// Введённый пользователем адрес — стандартная переменная документа
	/// `title` (по ней же называется вкладка).
	inline constexpr const char* kTitle = "title";
	/// Собранный адрес запроса: базовый адрес с query-параметрами из `params`.
	/// Это стандартная переменная `location` — подсказка вкладки.
	inline constexpr const char* kLocation = "location";
	inline constexpr const char* kMethod = "method";
	/// Режим отправки тела: none, json, urlencoded, multipart.
	inline constexpr const char* kBodyMode = "body-mode";
	/// Тело JSON (историческое имя `body`).
	inline constexpr const char* kBody = "body";
	/// Пары application/x-www-form-urlencoded.
	inline constexpr const char* kBodyForm = "body-form";
	/// Пары multipart/form-data.
	inline constexpr const char* kBodyMultipart = "body-multipart";
	inline constexpr const char* kParams = "params";
	inline constexpr const char* kParamsAlias = "query";
	inline constexpr const char* kHeaders = "headers";
	/// Заголовки ответа (отдельно от заголовков запроса headers).
	inline constexpr const char* kResponseHeaders = "response-headers";
	inline constexpr const char* kSslPolicy = "ssl-policy";
	inline constexpr const char* kSslCaFile = "ssl-ca-file";
	inline constexpr const char* kHandler = "handler";
	/// Тайм-аут ожидания ответа, мс; 0 — бесконечно (по умолчанию сервиса).
	inline constexpr const char* kTimeoutMs = "timeout-ms";
	/// Тайм-аут подключения, мс; 0 — бесконечно (по умолчанию сервиса).
	inline constexpr const char* kConnectionTimeoutMs = "connection-timeout-ms";
	/// Подробный вывод запроса в консоль (лог).
	inline constexpr const char* kVerbose = "verbose";

	/// Собранный запрос (JSON): метод, итоговый URL с query, заголовки, тело,
	/// тайм-ауты. Пишется перед отправкой и не меняет location.
	inline constexpr const char* kRequest = "request";

	/// Результат запроса.
	inline constexpr const char* kData = "data";
	inline constexpr const char* kContentType = "content-type";
	inline constexpr const char* kContentTypeAlias = "contentType";
	inline constexpr const char* kStatusCode = "status-code";
	inline constexpr const char* kStatusText = "status-text";
	inline constexpr const char* kError = "error";
	inline constexpr const char* kErrorCode = "error-code";
	inline constexpr const char* kElapsedMs = "elapsed-ms";
	inline constexpr const char* kSize = "size";
	/// Фактический адрес ответа (после редиректов). `url` — устаревший
	/// алиас для совместимости; на поле location он больше не влияет.
	inline constexpr const char* kResponseUrl = "response-url";
	inline constexpr const char* kUrlLegacy = "url";

	/// Событие контекста: запрос завершён, результат уже записан в переменные.
	inline constexpr const char* kCompleteEvent = "fetch-api.complete";
} // namespace FetchApiVariables

/// Разбор и форматирование пар «имя → значение».
///
/// Понимает три формы записи:
/// - по строке на пару (`Content-Type: application/json`);
/// - через `;` (`a=1; b=2`), как в командах;
/// - как query-строку URL (`?a=1&b=2`).
/// Разделитель пары — первый `:` или `=`. Пустые строки и строки,
/// начинающиеся с `#`, пропускаются. В записи `имя: значение` символы `&`
/// и `;` (кроме разделителя `; `) остаются частью значения, поэтому вывод
/// `formatKeyValues` читается обратно без потерь.
namespace FetchApiFormat {
	FetchApiKeyValues parseKeyValues(const QString& text);
	QString formatKeyValues(const FetchApiKeyValues& values);

	/// Заголовки ответа в формате пар «имя → значение».
	FetchApiKeyValues headersMap(const QHttpHeaders& headers);
	/// Заголовки ответа по строке на заголовок (`Имя: значение`).
	QString formatHeaders(const QHttpHeaders& headers);
	/// Имя заголовка в привычном виде (`Content-Type` вместо `content-type`).
	QString headerName(const QString& name);
	/// Значение заголовка без учёта регистра имени; пустая строка, если нет.
	QString headerValue(const QHttpHeaders& headers, const QString& name);
	/// Все значения заголовка (например, несколько Set-Cookie).
	QStringList headerValues(const QHttpHeaders& headers, const QString& name);

	/// Mime-тип из `Content-Type` без параметров, в нижнем регистре.
	/// Пустая строка — заголовка нет.
	QString contentTypeMime(const QString& contentType);
	/// Значение параметра `charset` из `Content-Type` (без кавычек).
	/// Пустая строка — кодировка не задана.
	QString contentTypeCharset(const QString& contentType);
} // namespace FetchApiFormat
