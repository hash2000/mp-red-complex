#pragma once
#include "Content/FetchApiModule/models/fetch_api_result.h"
#include "Content/FetchApiModule/models/fetch_api_types.h"

#include <QWidget>

#include <memory>

class FetchApiOpt;
class FetchApiService;
class FetchApiHeadersService;
class LanguageService;

/// Параметры встроенных текстовых редакторов FetchApi: тело запроса, тело
/// ответа и текстовый вид заголовков/параметров. Набор одинаков у обоих
/// редакторов; ширина табуляции — общий системный параметр
/// `documents.text.tab.spaces`, поэтому отдельной настройки нет.
struct FetchApiEditorSettings {
	/// Перенос длинных строк.
	bool wordWrap = false;
	/// Размер шрифта в пунктах; 0 — оставить текущий.
	int fontSize = 0;
	/// Семейство шрифта; пустая строка — оставить текущее.
	QString fontFamily;
	/// Ширина табуляции в символах (из системного параметра, не настройка).
	int tabWidth = 2;
	/// Показывать номера строк.
	bool lineNumbers = false;
	/// Сворачивать блоки языка.
	bool folding = false;
	/// Идентификатор языка подсветки; пусто — язык по типу содержимого.
	QString language;
};

/// Виджет «аналог Postman»: редактор REST-запроса и просмотр ответа.
///
/// Виджет самостоятелен: он не знает о документе и его контексте. Параметры
/// запроса он отдаёт через `requestOptions()`, выполняет запрос сам (через
/// `FetchApiService`) и сообщает о завершении сигналом `requestFinished`.
/// Документ, которому принадлежит виджет, решает, что делать с результатом.
///
/// Ответ показывается в text-editor (`PagedTextEditor`) в режиме только
/// чтения: кодировка берётся из `charset` заголовка `Content-Type`, язык
/// подсветки — из mime-типа ответа (сервис передаёт документ). Без
/// `Content-Type` тело показывается как обычный текст.
class FetchApiWidget : public QWidget {
	Q_OBJECT
public:
	explicit FetchApiWidget(FetchApiService* service, QWidget* parent = nullptr);
	~FetchApiWidget() override;

	/// Параметры запроса из полей редактора, включая авторизацию.
	FetchApiOpt requestOptions() const;

	/// Собранный запрос компактным JSON: метод, URL с query, заголовки, тело,
	/// тайм-ауты. В отличие от requestOptions() не читает файл CA: сертификаты
	/// в JSON не входят, а переменная `request` обновляется при каждой правке.
	QString requestJson() const;

	// -------------------------------------------------------- параметры запроса
	/// Адрес, введённый пользователем (строка адреса, без параметров).
	QString location() const;
	void setLocation(const QString& location);
	/// Собранный адрес запроса: введённый адрес с query-параметрами.
	QString requestUrl() const;
	FetchApiMethod method() const;
	void setMethod(FetchApiMethod method);

	/// Режим отправки тела: none/json/urlencoded/multipart.
	FetchApiBodyMode bodyMode() const;
	void setBodyMode(FetchApiBodyMode mode);

	/// JSON-тело (историческое `body`).
	QString bodyText() const;
	void setBodyText(const QString& text);

	/// Пары application/x-www-form-urlencoded (`body-form`).
	QString formBodyFormatted() const;
	void setFormBodyFormatted(const QString& text);

	/// Пары multipart/form-data (`body-multipart`).
	QString multipartBodyFormatted() const;
	void setMultipartBodyFormatted(const QString& text);

	/// Текущее тело в текстовом виде — то, что копируется в документ или
	/// буфер обмена. Для формы это пары `имя: значение`.
	QString currentBodyText() const;
	/// Текст ответа (для копирования в документ).
	QString responseBodyText() const;

	QString parametersFormatted() const;
	void setParametersFormatted(const QString& parameters);

	QString headersFormatted() const;
	void setHeadersFormatted(const QString& headers);

	FetchApiSslPolicy sslPolicy() const;
	void setSslPolicy(FetchApiSslPolicy policy);

	QString caFile() const;
	void setCaFile(const QString& path);

	FetchApiHandlerType handler() const;
	void setHandler(FetchApiHandlerType handler);

	/// Тайм-аут ответа, мс: -1 — умолчание сервиса, 0 — бесконечно.
	int timeoutMs() const;
	void setTimeoutMs(int value);
	/// Тайм-аут подключения, мс: -1 — умолчание сервиса, 0 — бесконечно.
	int connectionTimeoutMs() const;
	void setConnectionTimeoutMs(int value);

	/// Подробный вывод запроса в лог.
	bool verbose() const;
	void setVerbose(bool value);

	// --------------------------------------- параметры встроенных редакторов
	/// Параметры редакторов запроса: тело, текстовый вид заголовков и
	/// параметров. Документ берёт значения из `documents.text.*` и даёт
	/// менять их в панели «Свойства».
	FetchApiEditorSettings requestEditorSettings() const;
	void setRequestEditorSettings(const FetchApiEditorSettings& settings);

	/// Фактический язык подсветки редактора запроса (с учётом «Авто»).
	/// Пустая строка — подсветка не выбрана.
	QString requestHighlightLanguage() const;

	/// Параметры редактора ответа (`PagedTextEditor`).
	FetchApiEditorSettings responseEditorSettings() const;
	void setResponseEditorSettings(const FetchApiEditorSettings& settings);

	/// Фактический язык подсветки редактора ответа (с учётом «Авто»).
	QString responseHighlightLanguage() const;

	// ---------------------------------------------------------- состояние ответа
	void showResult(const FetchApiResult& result);
	void showError(const QString& message);
	void showProgress(qint64 received, qint64 total);
	void clearResult();

	bool isBusy() const;
	/// Идентификатор текущего выполняемого запроса (пусто, если запрос не идёт).
	QString currentRequestId() const;

	/// Сервис подсветки для text-editor'а ответа и текстового вида параметров.
	/// nullptr — без подсветки.
	void setLanguageService(const LanguageService* service);
	const LanguageService* languageService() const;

	/// Справочник известных заголовков для диалога кнопки «+» в заголовках.
	/// nullptr — диалог показывает стандартный набор.
	void setHeadersService(FetchApiHeadersService* service);

public slots:
	/// Отправить запрос из текущих параметров редактора.
	void sendRequest();
	/// Отменить выполняющийся запрос этого виджета. Повторный вызов безопасен.
	void cancelRequest();

signals:
	/// Пользователь изменил параметры запроса (адрес, метод, тело, параметры,
	/// заголовки, авторизацию): документ переносит их в переменные контекста.
	void requestEdited();
	void requestStarted();
	void downloadProgress(qint64 received, qint64 total);
	void requestFinished(const FetchApiResult& result);
	void requestFailed(const QString& message);

	/// Открыть тело запроса во внешнем документе-редакторе.
	void editRequestBodyRequested();
	/// Скопировать тело (запроса или ответа) в новый документ.
	void copyBodyToDocumentRequested(bool response);

private:
	class Private;
	std::unique_ptr<Private> d;
};
