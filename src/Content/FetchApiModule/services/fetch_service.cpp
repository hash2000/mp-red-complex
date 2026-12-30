#include "Content/FetchApiModule/services/fetch_service.h"
#include "Content/FetchApiModule/models/fetch_opt.h"
#include "Libs/Resources/resources.h"

#include <QDebug>
#include <QElapsedTimer>
#include <QHash>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSslError>
#include <QTimer>
#include <QUuid>

#include <chrono>

namespace {

constexpr int kDefaultTimeoutMs = 30000;
constexpr int kDefaultConnectionTimeoutMs = 10000;
const char* kTimeoutVariable = "fetch-api.timeoutMs";
const char* kConnectionTimeoutVariable = "fetch-api.connectionTimeoutMs";
const char* kUserAgentVariable = "fetch-api.userAgent";
const char* kUserAgentDefault = "RedComplex-FetchApi/1.0";
const char* kUserAgentHeader = "User-Agent";

} // namespace

class FetchApiService::Private {
public:
	/// Состояние одного выполняющегося запроса.
	struct Pending {
		QString id;
		QElapsedTimer timer;
		FetchApiMethod method = FetchApiMethod::Get;
		QString location;
		FetchApiSslPolicy sslPolicy = FetchApiSslPolicy::Strict;
		QList<QSslCertificate> customCa;
		bool verbose = false;
		/// Тайм-аут подключения сработал: запрос прерван до отправки.
		bool connectionTimedOut = false;
		/// Запрос прерван по просьбе вызывающей стороны (`cancelRequest`).
		bool userCancelled = false;
	};

	Private(FetchApiService* parent) : q(parent) { }
	FetchApiService* q;

	Resources* resources = nullptr;
	QNetworkAccessManager* networkManager = nullptr;
	QHash<QNetworkReply*, Pending> pending;
	QString lastError;

	bool fail(const QString& message);
	int defaultTimeoutMs() const;
	int defaultConnectionTimeoutMs() const;
	QString userAgent() const;

	/// Таймер подключения: прерывает запрос, если соединение не установилось
	/// за отведённое время. Возвращает таймер (владелец — reply) или nullptr.
	void armConnectionTimeout(QNetworkReply* reply, int timeoutMs);
	void applySslPolicy(QNetworkReply* reply, const Pending& state);
	FetchApiResult buildResult(QNetworkReply* reply, const Pending& state) const;
	static QString transportErrorMessage(QNetworkReply* reply);
};

FetchApiService::FetchApiService(Resources* resources, QObject* parent)
	: QObject(parent)
	, d(std::make_unique<Private>(this)) {
	d->resources = resources;
	// Менеджер — дочерний объект сервиса: владелец сервиса — реестр сервисов,
	// а сетевые объекты живут ровно столько же, сколько сам сервис.
	d->networkManager = new QNetworkAccessManager(this);

	qRegisterMetaType<FetchApiResult>("FetchApiResult");
}

FetchApiService::~FetchApiService() = default;

bool FetchApiService::Private::fail(const QString& message) {
	lastError = message;
	emit q->errorOccurred(message);
	return false;
}

int FetchApiService::Private::defaultTimeoutMs() const {
	int value = kDefaultTimeoutMs;
	if (resources) {
		value = resources->Variables.get(QString::fromLatin1(kTimeoutVariable), value).toInt();
	}

	// 0 — бесконечно: явное значение не заменяется умолчанием.
	return value >= 0 ? value : kDefaultTimeoutMs;
}

int FetchApiService::Private::defaultConnectionTimeoutMs() const {
	int value = kDefaultConnectionTimeoutMs;
	if (resources) {
		value = resources->Variables
			.get(QString::fromLatin1(kConnectionTimeoutVariable), value).toInt();
	}

	return value >= 0 ? value : kDefaultConnectionTimeoutMs;
}

QString FetchApiService::Private::userAgent() const {
	const auto fallback = QString::fromLatin1(kUserAgentDefault);
	if (!resources) {
		return fallback;
	}

	const auto value = resources->Variables
		.get(QString::fromLatin1(kUserAgentVariable), fallback).toString();
	return value.isEmpty() ? fallback : value;
}

void FetchApiService::Private::armConnectionTimeout(QNetworkReply* reply, int timeoutMs) {
	if (!reply || timeoutMs <= 0) {
		return;
	}

	// Подключение считается установленным, когда запрос отправлен серверу
	// (requestSent); для ответа, пришедшего раньше, сигналом служит
	// metaDataChanged. С этого момента действует тайм-аут ответа.
	auto* timer = new QTimer(reply);
	timer->setSingleShot(true);
	timer->setInterval(timeoutMs);
	QObject::connect(timer, &QTimer::timeout, reply, [this, reply]() {
		const auto it = pending.find(reply);
		if (it != pending.end()) {
			it->connectionTimedOut = true;
		}

		reply->abort();
	});
	QObject::connect(reply, &QNetworkReply::requestSent, timer, &QTimer::stop);
	QObject::connect(reply, &QNetworkReply::metaDataChanged, timer, &QTimer::stop);
	QObject::connect(reply, &QNetworkReply::finished, timer, &QTimer::stop);
	timer->start();
}

void FetchApiService::Private::applySslPolicy(QNetworkReply* reply, const Pending& state) {
	if (!reply) {
		return;
	}

	// Политика проверяется на каждую ошибку TLS: Strict — ошибку не подавляем,
	// запрос завершится со штатной ошибкой проверки сертификата.
	QObject::connect(reply, &QNetworkReply::sslErrors, q,
		[reply, state](const QList<QSslError>& errors) {
			switch (state.sslPolicy) {
			case FetchApiSslPolicy::IgnoreErrors:
				reply->ignoreSslErrors();
				break;
			case FetchApiSslPolicy::TrustCustomCa: {
				// Доверяем только сертификатам из набора: остальные ошибки
				// остаются и прерывают запрос.
				QList<QSslError> trusted;
				for (const auto& error : errors) {
					const auto certificate = error.certificate();
					if (certificate.isNull()) {
						continue;
					}

					for (const auto& ca : state.customCa) {
						if (ca == certificate) {
							trusted.append(error);
							break;
						}
					}
				}

				if (!trusted.isEmpty()) {
					reply->ignoreSslErrors(trusted);
				}
				break;
			}
			case FetchApiSslPolicy::Strict:
				break;
			}
		});
}

QString FetchApiService::Private::transportErrorMessage(QNetworkReply* reply) {
	if (!reply) {
		return QStringLiteral("Запрос не выполнен");
	}

	switch (reply->error()) {
	case QNetworkReply::TimeoutError:
	case QNetworkReply::OperationCanceledError:
		return QStringLiteral("Превышено время ожидания ответа");
	case QNetworkReply::HostNotFoundError:
		return QStringLiteral("Узел не найден: %1").arg(reply->url().host());
	case QNetworkReply::ConnectionRefusedError:
		return QStringLiteral("Соединение отклонено: %1").arg(reply->url().host());
	case QNetworkReply::SslHandshakeFailedError:
		return QStringLiteral("Ошибка TLS: %1").arg(reply->errorString());
	default:
		return reply->errorString();
	}
}

FetchApiResult FetchApiService::Private::buildResult(QNetworkReply* reply,
	const Pending& state) const {
	FetchApiResult result;
	result.requestId = state.id;
	result.method = state.method;
	result.location = state.location;
	result.elapsedMs = state.timer.isValid() ? state.timer.elapsed() : 0;

	if (!reply) {
		result.failed = true;
		result.errorString = QStringLiteral("Запрос не выполнен");
		return result;
	}

	result.url = reply->url();
	result.statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
	result.statusText = reply->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString();
	result.headers = reply->headers();
	// У прерванного запроса (abort) устройство уже закрыто: readAll() ругается.
	result.data = reply->isOpen() ? reply->readAll() : QByteArray();
	result.size = result.data.size();
	result.errorCode = static_cast<int>(reply->error());

	if (state.userCancelled) {
		result.failed = true;
		result.cancelled = true;
		result.errorCode = static_cast<int>(QNetworkReply::OperationCanceledError);
		result.errorString = QStringLiteral("Запрос отменён");
		return result;
	}

	if (state.connectionTimedOut) {
		result.failed = true;
		result.errorCode = static_cast<int>(QNetworkReply::TimeoutError);
		result.errorString = QStringLiteral("Превышено время подключения");
		return result;
	}

	if (reply->error() != QNetworkReply::NoError) {
		result.failed = true;
		result.errorString = transportErrorMessage(reply);
		return result;
	}

	// Транспорт ошибки не дал: запрос выполнен, дальше оценивается HTTP-ответ.
	result.failed = false;

	if (result.statusCode == 0) {
		result.failed = true;
		result.errorString = QStringLiteral("Ответ не содержит HTTP-статуса");
		return result;
	}

	// Транспорт ошибки не дал, но HTTP-ответ сообщает об ошибке: тело и
	// заголовки сохраняются, запрос считается неуспешным.
	if (result.statusCode >= 400) {
		result.failed = true;
		result.errorString = result.statusText.isEmpty()
			? QStringLiteral("HTTP %1").arg(result.statusCode)
			: QStringLiteral("HTTP %1 %2").arg(result.statusCode).arg(result.statusText);
	}

	return result;
}

bool FetchApiService::execute(const FetchApiOpt& request, CompletionHandler onFinished,
	ProgressHandler onProgress, QString* requestId) {
	d->lastError.clear();
	if (requestId) {
		requestId->clear();
	}

	if (request.handler() != FetchApiHandlerType::Rest) {
		return d->fail(tr("Обработчик «%1» не поддерживается")
			.arg(Format<FetchApiHandlerType>::format(request.handler())));
	}

	if (request.location().trimmed().isEmpty()) {
		return d->fail(tr("Не задан адрес запроса"));
	}

	if (!request.isValid()) {
		return d->fail(tr("Некорректный адрес запроса: %1").arg(request.location()));
	}

	if (request.sslPolicy() == FetchApiSslPolicy::TrustCustomCa
		&& request.customCaCertificates().isEmpty()) {
		return d->fail(tr("Политика TLS «trust-custom-ca» требует CA-сертификат"));
	}

	if (!d->networkManager) {
		return d->fail(tr("Сетевое окружение недоступно"));
	}

	auto networkRequest = request.request();

	// Тайм-аут ответа: значение модели (0 — бесконечно) либо умолчание сервиса.
	const int responseTimeout = request.timeoutMs() >= 0
		? request.timeoutMs()
		: d->defaultTimeoutMs();
	networkRequest.setTransferTimeout(std::chrono::milliseconds(responseTimeout));

	// Тайм-аут подключения задаётся отдельно и обслуживается таймером:
	// QNetworkRequest не умеет ограничивать только установление соединения.
	const int connectionTimeout = request.connectionTimeoutMs() >= 0
		? request.connectionTimeoutMs()
		: d->defaultConnectionTimeoutMs();

	if (!networkRequest.hasRawHeader(kUserAgentHeader)) {
		networkRequest.setRawHeader(kUserAgentHeader, d->userAgent().toUtf8());
	}

	if (request.verbose()) {
		qInfo().noquote() << "fetch-api: request\n" + request.requestJson()
			+ QStringLiteral("\n") + request.describeRequest();
	}

	// Тело собирает модель: для JSON это сохранённый текст, для
	// urlencoded/multipart — пары соответствующей переменной. Режим none
	// даёт пустое тело, и оно не отправляется.
	const auto body = request.requestBody();

	QNetworkReply* reply = nullptr;
	switch (request.method()) {
	case FetchApiMethod::Get:
		reply = d->networkManager->get(networkRequest, body);
		break;
	case FetchApiMethod::Post:
		reply = d->networkManager->post(networkRequest, body);
		break;
	case FetchApiMethod::Put:
		reply = d->networkManager->sendCustomRequest(networkRequest, "PUT", body);
		break;
	case FetchApiMethod::Delete:
		reply = d->networkManager->sendCustomRequest(networkRequest, "DELETE", body);
		break;
	case FetchApiMethod::Patch:
		reply = d->networkManager->sendCustomRequest(networkRequest, "PATCH", body);
		break;
	case FetchApiMethod::Head:
		reply = d->networkManager->head(networkRequest);
		break;
	}

	if (!reply) {
		return d->fail(tr("Не удалось отправить запрос: %1").arg(request.describe()));
	}

	Private::Pending state;
	state.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	if (requestId) {
		*requestId = state.id;
	}
	state.timer.start();
	state.method = request.method();
	state.location = request.location();
	state.sslPolicy = request.sslPolicy();
	state.customCa = request.customCaCertificates();
	state.verbose = request.verbose();

	d->pending.insert(reply, state);
	d->applySslPolicy(reply, state);
	d->armConnectionTimeout(reply, connectionTimeout);

	const QString requestIdValue = state.id;
	connect(reply, &QNetworkReply::downloadProgress, this,
		[this, requestIdValue](qint64 received, qint64 total) {
			emit downloadProgress(requestIdValue, received, total);
		});

	if (onProgress) {
		connect(reply, &QNetworkReply::downloadProgress, this,
			[onProgress](qint64 received, qint64 total) {
				onProgress(received, total);
			});
	}

	connect(reply, &QNetworkReply::finished, this, [this, reply, onFinished]() {
		const auto state = d->pending.take(reply);
		const auto result = d->buildResult(reply, state);
		reply->deleteLater();

		if (state.verbose) {
			qInfo().noquote() << QStringLiteral("fetch-api: response %1 %2, %3 bytes, %4 ms")
				.arg(result.statusCode)
				.arg(result.statusText)
				.arg(result.size)
				.arg(result.elapsedMs)
				+ (result.failed
					? QStringLiteral("\n") + result.errorMessage()
					: QStringLiteral("\n") + result.headersFormatted());
		}

		emit requestFinished(result);
		if (result.failed && !result.cancelled) {
			emit requestFailed(result.requestId, result.errorMessage());
		}

		if (onFinished) {
			onFinished(result);
		}
	});

	emit requestStarted(requestIdValue);
	return true;
}

QString FetchApiService::lastError() const {
	return d->lastError;
}

int FetchApiService::pendingRequests() const {
	return static_cast<int>(d->pending.size());
}

bool FetchApiService::cancelRequest(const QString& requestId) {
	if (requestId.isEmpty()) {
		return false;
	}

	QNetworkReply* target = nullptr;
	for (auto it = d->pending.begin(); it != d->pending.end(); ++it) {
		if (it->id == requestId) {
			it->userCancelled = true;
			target = it.key();
			break;
		}
	}

	if (!target) {
		return false;
	}

	target->abort();
	return true;
}

void FetchApiService::cancelAll() {
	const auto replies = d->pending.keys();
	for (auto* reply : replies) {
		if (reply) {
			if (d->pending.contains(reply)) {
				d->pending[reply].userCancelled = true;
			}
			reply->abort();
		}
	}
}
