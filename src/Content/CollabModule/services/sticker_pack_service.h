#pragma once
#include <QByteArray>
#include <QObject>
#include <QPixmap>
#include <QString>
#include <QVector>

#include <functional>
#include <memory>
#include <optional>

class CollabMediaStore;
class DatabasesService;
class SQLiteConnection;

/// Стикер внутри самодостаточной базы `stickers`: байты (картинка, gif или
/// короткое видео), mime, длительность и sha256-хеш содержимого.
///
/// `mediaHash` вычисляется один раз при добавлении/импорте и хранится в строке;
/// при показе стикера хеш не пересчитывается. `data` заполняется при чтении с
/// `includeData = true` и в методах чтения одного стикера.
struct StickerInfo {
	QString id;
	QString packId;
	QString name;
	QString emoji;
	QString mediaHash;
	QString mime = QStringLiteral("image/png");
	qint64 durationMs = 0;
	int width = 0;
	int height = 0;
	int sortOrder = 0;
	QByteArray data;
};

struct StickerPackInfo {
	QString id;
	QString name;
	QString title;
	QString description;
	QString author;
	qint64 updatedAtMs = 0;
	int stickerCount = 0;
};

/// Стикер-паки в самодостаточной незашифрованной базе типа `stickers`.
///
/// Картинки, gif и короткие видео лежат прямо в BLOB-колонке `stickers.data`
/// вместе с mime и хешем `media_hash`. База паков ни от какой медиа-БД не
/// зависит и может свободно переноситься, открываться отдельным файлом и
/// экспортироваться/импортироваться в ZIP. Колонка `media_hash` — лишь кеш
/// sha256 содержимого для дедупликации и проверки целостности, а не ссылка
/// на другую базу.
class StickerPackService final : public QObject {
	Q_OBJECT

public:
	/// `legacyMedia` — необязательный источник байтов только для однократной
	/// миграции строк старого формата (где `data` ещё пуст). Дальше хранение и
	/// чтение паков используют только свои BLOB-поля.
	explicit StickerPackService(DatabasesService* databases,
		CollabMediaStore* legacyMedia = nullptr, QObject* parent = nullptr,
		const QString& databasePath = {});
	~StickerPackService() override;

	void setMediaStore(CollabMediaStore* legacyMedia);
	CollabMediaStore* mediaStore() const;
	DatabasesService* databasesService() const;

	QString databasePath() const;
	void setDatabasePath(const QString& path);
	bool verifyDatabase(QString* error = nullptr) const;

	QVector<StickerPackInfo> packs() const;
	std::optional<StickerPackInfo> findPack(const QString& idOrName) const;
	QVector<StickerInfo> packStickers(const QString& packId,
		bool includeData = false) const;
	std::optional<StickerInfo> findSticker(const QString& token) const;
	/// Полная запись стикера вместе с байтами BLOB и mime по токену.
	std::optional<StickerInfo> stickerMedia(const QString& token) const;

	QString createPack(const QString& name, const QString& title,
		const QString& description = {}, QString* error = nullptr);
	bool savePack(const QString& packId, const QString& name,
		const QString& title, const QString& description,
		const QVector<StickerInfo>& stickers, QString* savedPackId,
		QString* error = nullptr);
	bool updatePack(const QString& packId, const QString& name,
		const QString& title, const QString& description,
		QString* error = nullptr);
	bool removePack(const QString& packId, QString* error = nullptr);

	std::optional<StickerInfo> addStickerFromFile(const QString& packId,
		const QString& filePath, const QString& name = {},
		QString* error = nullptr);
	std::optional<StickerInfo> addStickerFromData(const QString& packId,
		const QByteArray& data, const QString& mime, const QString& name,
		const QString& emoji = {}, QString* error = nullptr,
		qint64 durationMs = 0);
	bool updateSticker(const QString& stickerId, const QString& name,
		const QString& emoji, QString* error = nullptr);
	bool removeSticker(const QString& stickerId, QString* error = nullptr);

	/// Пак для принятых от других пользователей стикеров: `name` = `downloads`.
	QString ensureDownloadsPack();
	/// Сохранить полученный стикер в пак `downloads` с дедупликацией по
	/// sha256: одинаковый хеш не создаёт копий (обновляется `last_used_at`).
	/// Хеш берётся из `verifiedHash` (если уже проверен транспортом) или
	/// считается один раз здесь. Пак `downloads` ограничен
	/// `kDownloadsMaxStickers` по LRU и никогда не трогает пользовательские паки.
	std::optional<StickerInfo> saveDownloadedSticker(const QByteArray& data,
		const QString& mime, const QString& name, const QString& emoji = {},
		qint64 durationMs = 0, const QString& verifiedHash = {},
		QString* error = nullptr);

	static constexpr int kDownloadsMaxStickers = 500;
	static constexpr qint64 kMaxStickerBytes = 32LL * 1024 * 1024;
	static const char* kDownloadsPackId;

	static QString markdownToken(const QString& packName, const QString& stickerName);
	QByteArray stickerData(const QString& token) const;
	QPixmap stickerPixmap(const QString& token) const;

	bool exportPack(const QString& packId, const QString& zipPath,
		QString* error = nullptr) const;
	bool exportStickerItems(const QString& packName, const QString& title,
		const QString& description, const QVector<StickerInfo>& stickers,
		const QString& zipPath, QString* error = nullptr) const;
	std::optional<QString> importPack(const QString& zipPath, QString* error = nullptr);

	static bool isValidPackName(const QString& name);
	static QString sanitizeStickerName(const QString& raw);
	static bool isSupportedStickerFile(const QString& filePath);

signals:
	void packsChanged();

private:
	SQLiteConnection* connection() const;
	void backfillLegacyBlobs(SQLiteConnection* db) const;
	QString uniqueStickerName(const QString& packId, const QString& base,
		const QString& excludeId = {}) const;

	DatabasesService* databases = nullptr;
	CollabMediaStore* legacyMedia = nullptr;
	std::function<QByteArray(const QString& hash)> legacyLookup;
	QString targetPath;
	mutable bool backfillChecked = false;
};
