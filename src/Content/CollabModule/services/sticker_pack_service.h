#pragma once
#include <QByteArray>
#include <QObject>
#include <QPixmap>
#include <QString>
#include <QVector>

#include <memory>
#include <optional>

class CollabMediaStore;
class DatabasesService;
class SQLiteConnection;

struct StickerInfo {
	QString id;
	QString packId;
	QString name;
	QString emoji;
	QString mediaHash;
	int width = 0;
	int height = 0;
	int sortOrder = 0;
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

/// Стикер-паки в одной базе типа `stickers` (`packs` + `stickers`).
///
/// Картинки стикеров хранятся в общем медиа-хранилище `CollabMediaStore` по
/// `mediaHash`, поэтому в сообщение уходит только токен `:имяПака/имяСтикера:`,
/// а лента показывает саму картинку из общего медиа-кеша. Пак экспортируется
/// в ZIP-архив (`pack.json` + файлы картинок) и импортируется обратно с
/// дедупликацией медиа по sha256.
class StickerPackService final : public QObject {
	Q_OBJECT

public:
	explicit StickerPackService(DatabasesService* databases,
		CollabMediaStore* mediaStore, QObject* parent = nullptr,
		const QString& databasePath = {});
	~StickerPackService() override;

	void setMediaStore(CollabMediaStore* store);
	CollabMediaStore* mediaStore() const;
	DatabasesService* databasesService() const;

	/// Файл базы `stickers` этого сервиса: пустая строка — общая база
	/// (`<path.profile>/data/stickers.db`), непустая — открытый пользователем файл.
	/// Базы типа `stickers` никогда не шифруются (`encrypted: false`).
	QString databasePath() const;
	void setDatabasePath(const QString& path);
	bool verifyDatabase(QString* error = nullptr) const;

	QVector<StickerPackInfo> packs() const;
	std::optional<StickerPackInfo> findPack(const QString& idOrName) const;
	QVector<StickerInfo> packStickers(const QString& packId) const;
	std::optional<StickerInfo> findSticker(const QString& token) const;

	QString createPack(const QString& name, const QString& title,
		const QString& description = {}, QString* error = nullptr);
	/// Транзакционно сохраняет пак и переданный набор стикеров целиком в базу
	/// этого сервиса: при пустом `packId` создаёт пак, иначе обновляет существующий
	/// и заменяет его список стикеров (включая удалённые из списка).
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
		const QString& emoji = {}, QString* error = nullptr);
	bool updateSticker(const QString& stickerId, const QString& name,
		const QString& emoji, QString* error = nullptr);
	bool removeSticker(const QString& stickerId, QString* error = nullptr);

	/// Токен разметки сообщения для вставки стикера: `:pack/name:`.
	static QString markdownToken(const QString& packName, const QString& stickerName);

	/// Байты картинки стикера по токену (`pack/name` или одиночному `name`,
	/// допускаются внешние двоеточия `:pack/name:`).
	QByteArray stickerData(const QString& token) const;
	QPixmap stickerPixmap(const QString& token) const;

	bool exportPack(const QString& packId, const QString& zipPath,
		QString* error = nullptr) const;
	/// Экспорт переданного набора стикеров в ZIP (для выбранного подмножества
	/// или несохранённого набора документа). Пустой список стикеров — ошибка.
	bool exportStickerItems(const QString& packName, const QString& title,
		const QString& description, const QVector<StickerInfo>& stickers,
		const QString& zipPath, QString* error = nullptr) const;
	/// Импорт пака из ZIP; возвращает id созданного пака (nullopt при ошибке).
	std::optional<QString> importPack(const QString& zipPath, QString* error = nullptr);

	static bool isValidPackName(const QString& name);
	static QString sanitizeStickerName(const QString& raw);

signals:
	void packsChanged();

private:
	SQLiteConnection* connection() const;
	QString uniqueStickerName(const QString& packId, const QString& base) const;

	DatabasesService* databases = nullptr;
	CollabMediaStore* media = nullptr;
	QString targetPath;
};
