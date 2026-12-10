#pragma once
#include <QObject>
#include <QString>
#include <QUrl>

#include <memory>

/// Параметры отправки накопленных отчётов.
struct CrashUploaderOptions {
	/// HTTP(S)-приёмник: принимает multipart с полями report и dump.
	QUrl endpoint;
	/// Каталог отчётов; после успешной отправки пара переносится в uploaded/.
	QString directory;
	/// Необязательный токен: уходит в заголовке X-Diag-Token.
	QString token;
	int intervalSeconds = 300;
	/// Сколько раз пробовать один отчёт за сессию.
	int maxAttempts = 5;
};

/// Отправляет накопленные отчёты на сервер. Работает в фоне и не мешает
/// запуску: падение пишет дамп, отправка происходит при следующих запусках
/// (в том числе офлайн-очередь прошлых сессий).
class CrashReportUploader final : public QObject {
	Q_OBJECT

public:
	explicit CrashReportUploader(QObject* parent = nullptr);
	~CrashReportUploader() override;

	CrashReportUploader(const CrashReportUploader&) = delete;
	CrashReportUploader& operator=(const CrashReportUploader&) = delete;

	bool start(const CrashUploaderOptions& options);
	void stop();
	bool isActive() const;
	QUrl endpoint() const;
	void uploadPending();

	/// Активный загрузчик отчётов; nullptr — отправка не настроена.
	static CrashReportUploader* active();

signals:
	void reportUploaded(const QString& reportPath);
	void uploadFailed(const QString& reportPath, const QString& error);

private:
	class Private;
	std::unique_ptr<Private> d;
};
