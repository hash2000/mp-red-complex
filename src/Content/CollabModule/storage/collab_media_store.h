#pragma once
#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QVector>

#include <memory>
#include <optional>

class CommandContext;
class DatabasesService;
class SQLiteConnection;

/// Метаданные одного медиа-объекта в хранилище (`attachments[]` сообщения).
struct CollabMediaInfo {
	QString hash;
	QString mime;
	qint64 size = 0;
	int width = 0;
	int height = 0;
	qint64 durationMs = 0;
	qint64 createdAtMs = 0;
	qint64 lastUsedAtMs = 0;

	QJsonObject toJson() const;
	static CollabMediaInfo fromJson(const QJsonObject& object);
};

/// Content-addressed медиа-хранилище профиля (тип базы `collab_media`).
///
/// Ключ объекта — sha256 в hex; в markdown вставляется ссылка `media:<hash>`,
/// а не путь к локальному файлу. Это личный медиа-кеш профиля для файлов,
/// картинок и видео, пересылаемых между пользователями в чате (может содержать личную
/// информацию, база незашифрованная, но живёт в каталоге профиля). Стикер-паки
/// от этого хранилища не зависят: их байты лежат в BLOB базы `stickers`, а
/// медиа-кеш используется лишь как транспорт для доставки и кеш показа.
/// Дедупликация по хешу, квоты `chat.media.maxBytes`, `chat.media.cacheDays` и
/// `chat.attachment.maxBytes`, вытеснение LRU по `last_used_at`. Если база
/// недоступна, объекты сеанса живут в кеше памяти и доступны для показа и сети.
class CollabMediaStore final : public QObject {
	Q_OBJECT

public:
	static constexpr const char* kSourcePrefix = "media:";

	explicit CollabMediaStore(DatabasesService* databases,
		std::shared_ptr<CommandContext> globalContext = {},
		QObject* parent = nullptr);
	~CollabMediaStore() override;

	static QString sourceForHash(const QString& hash);
	static std::optional<QString> hashFromSource(const QString& source);
	static QString hashForData(const QByteArray& data);
	static bool isHexHash(const QString& hash);

	static QString mimeForFile(const QString& filePath);
	static bool isImageMime(const QString& mime);
	static bool isVideoMime(const QString& mime);
	static bool isVideoFile(const QString& filePath);
	static bool isImageFile(const QString& filePath);

	qint64 maxAttachmentBytes() const;
	qint64 maxCacheBytes() const;
	int cacheDays() const;
	bool autoDownload() const;
	QString databaseAlias() const;

	/// Сохранить данные; возвращает sha256-хеш. При превышении лимита
	/// вложения или пустых данных возвращает пустую строку и заполняет error.
	QString put(const QByteArray& data, const QString& mime,
		qint64 durationMs = 0, QString* error = nullptr);

	/// Импортировать файл и вернуть источник `media:<hash>` (не путь).
	QString importFileSource(const QString& filePath, bool* isVideo = nullptr,
		QString* error = nullptr);

	QByteArray get(const QString& hash) const;
	QByteArray dataForSource(const QString& source) const;
	bool has(const QString& hash) const;
	std::optional<CollabMediaInfo> info(const QString& hash) const;

	/// Собрать метаданные всех `media:<hash>` ссылок текста (для `attachments`).
	QVector<CollabMediaInfo> attachmentsForText(const QString& text) const;

	static QVector<QString> hashesInText(const QString& text);

	/// Материализовать объект во временный файл. Если задан `fileName`, имя и
	/// расширение берутся из него (только базовое имя, без пути), иначе — хеш и
	/// расширение по mime. Пусто — объекта нет или ошибка.
	QString materializeFile(const QString& hash,
		const QString& fileName = {}) const;

	qint64 totalStoredBytes() const;
	void prune(const QString& keepHash = {});

signals:
	/// Объект впервые появился в хранилище (локальная вставка или сеть).
	void mediaAvailable(const QString& hash);

private:
	SQLiteConnection* connection() const;
	void ensurePlaintextDatabaseFile() const;

	DatabasesService* databases = nullptr;
	std::shared_ptr<CommandContext> globalContext;
	mutable QHash<QString, QByteArray> memoryCache;
	mutable QHash<QString, QString> memoryMimes;
	mutable bool warnedMemoryOnly = false;
	mutable bool formatChecked = false;
};

Q_DECLARE_METATYPE(CollabMediaInfo)
