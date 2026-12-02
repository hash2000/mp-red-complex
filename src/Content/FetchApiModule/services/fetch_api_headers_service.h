#pragma once
#include "Content/FetchApiModule/models/fetch_api_header.h"

#include <QObject>
#include <QString>

#include <memory>

class DatabasesService;
class SQLiteConnection;

/// Справочник известных HTTP-заголовков в базе `fetch_api`.
///
/// Сервис не знает о документе и диалоге: он читает таблицу `headers` и
/// сохраняет в неё пользовательские заголовки. Если база недоступна (нет
/// профиля, тип базы не объявлен), чтение возвращает стандартный набор из
/// `FetchApiHeaders::standard()`.
class FetchApiHeadersService : public QObject {
	Q_OBJECT
public:
	explicit FetchApiHeadersService(DatabasesService* databases,
		QObject* parent = nullptr);
	~FetchApiHeadersService() override;

	/// Известные заголовки, отсортированные по имени. База недоступна —
	/// стандартный набор.
	QList<FetchApiHeader> headers() const;

	/// Сохранить заголовок (добавить или обновить значение и описание).
	/// false — причина в lastError().
	bool save(const FetchApiHeader& header, QString* error = nullptr);

	QString lastError() const;

private:
	SQLiteConnection* connection() const;
	void setError(const QString& message);

	DatabasesService* databases = nullptr;
	mutable QString errorText;
};
