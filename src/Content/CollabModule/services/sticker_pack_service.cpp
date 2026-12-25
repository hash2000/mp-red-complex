#include "Content/CollabModule/services/sticker_pack_service.h"

#include "Content/CollabModule/storage/collab_media_store.h"
#include "Content/CollabModule/storage/zip_archive.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QSet>
#include <QUuid>

namespace {

constexpr const char* kArchiveFormat = "redcomplex.stickerpack";

void setError(QString* error, const QString& message) {
	if (error) {
		*error = message;
	}
}

QByteArray readFileBytes(const QString& path, QString* error) {
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		setError(error, QStringLiteral("Не удалось прочитать файл %1.").arg(path));
		return {};
	}
	return file.readAll();
}

QImage decodeImage(const QByteArray& bytes) {
	return QImage::fromData(bytes);
}

QString packExtensionForMime(const QString& mime) {
	static const QHash<QString, QString> map = {
		{ QStringLiteral("image/png"), QStringLiteral("png") },
		{ QStringLiteral("image/jpeg"), QStringLiteral("jpg") },
		{ QStringLiteral("image/gif"), QStringLiteral("gif") },
		{ QStringLiteral("image/webp"), QStringLiteral("webp") },
		{ QStringLiteral("image/bmp"), QStringLiteral("bmp") },
		{ QStringLiteral("image/svg+xml"), QStringLiteral("svg") },
	};
	return map.value(mime, QStringLiteral("img"));
}

} // namespace

StickerPackService::StickerPackService(DatabasesService* databases,
	CollabMediaStore* mediaStore, QObject* parent, const QString& databasePath)
	: QObject(parent)
	, databases(databases)
	, media(mediaStore)
	, targetPath(databasePath) {
}

StickerPackService::~StickerPackService() = default;

void StickerPackService::setMediaStore(CollabMediaStore* store) {
	media = store;
}

CollabMediaStore* StickerPackService::mediaStore() const {
	return media;
}

SQLiteConnection* StickerPackService::connection() const {
	if (!databases) {
		return nullptr;
	}
	return targetPath.isEmpty()
		? databases->connection(QStringLiteral("stickers"))
		: databases->connection(QStringLiteral("stickers"), targetPath);
}

DatabasesService* StickerPackService::databasesService() const {
	return databases;
}

QString StickerPackService::databasePath() const {
	return targetPath;
}

void StickerPackService::setDatabasePath(const QString& path) {
	targetPath = path.trimmed();
}

bool StickerPackService::verifyDatabase(QString* error) const {
	SQLiteConnection* db = connection();
	if (!db) {
		setError(error, QStringLiteral("База стикер-паков недоступна или не открывается без шифрования."));
		return false;
	}
	return true;
}

bool StickerPackService::isValidPackName(const QString& name) {
	static const QRegularExpression pattern(QStringLiteral("^[A-Za-z0-9_]{1,48}$"));
	return pattern.match(name).hasMatch();
}

QString StickerPackService::sanitizeStickerName(const QString& raw) {
	QString result;
	for (const QChar ch : raw) {
		const bool valid = (ch >= QLatin1Char('a') && ch <= QLatin1Char('z'))
			|| (ch >= QLatin1Char('A') && ch <= QLatin1Char('Z'))
			|| (ch >= QLatin1Char('0') && ch <= QLatin1Char('9'))
			|| ch == QLatin1Char('_') || ch == QLatin1Char('+')
			|| ch == QLatin1Char('-');
		if (valid) {
			result.append(ch);
		}
		else if (result.isEmpty() || !result.endsWith(QLatin1Char('_'))) {
			result.append(QLatin1Char('_'));
		}
	}
	while (result.startsWith(QLatin1Char('_'))) {
		result.remove(0, 1);
	}
	while (result.endsWith(QLatin1Char('_'))) {
		result.chop(1);
	}
	if (result.isEmpty()) {
		result = QStringLiteral("sticker");
	}
	return result.left(48);
}

QVector<StickerPackInfo> StickerPackService::packs() const {
	QVector<StickerPackInfo> result;
	SQLiteConnection* db = connection();
	if (!db) {
		return result;
	}
	auto reader = db->executeQuery(QStringLiteral(
		"SELECT p.id, p.name, p.title, p.description, p.author, p.updated_at,"
		" COUNT(s.id) FROM packs p LEFT JOIN stickers s ON s.pack_id = p.id"
		" GROUP BY p.id ORDER BY p.updated_at DESC, p.title COLLATE NOCASE"));
	if (!reader) {
		return result;
	}
	while (reader->next()) {
		StickerPackInfo pack;
		pack.id = reader->value(0).toString();
		pack.name = reader->value(1).toString();
		pack.title = reader->value(2).toString();
		pack.description = reader->value(3).toString();
		pack.author = reader->value(4).toString();
		pack.updatedAtMs = reader->value(5).toLongLong();
		pack.stickerCount = reader->value(6).toInt();
		result.append(pack);
	}
	return result;
}

std::optional<StickerPackInfo> StickerPackService::findPack(
	const QString& idOrName) const {
	const QString key = idOrName.trimmed();
	if (key.isEmpty()) {
		return std::nullopt;
	}
	SQLiteConnection* db = connection();
	if (!db) {
		return std::nullopt;
	}
	auto reader = db->prepare(QStringLiteral(
		"SELECT p.id, p.name, p.title, p.description, p.author, p.updated_at,"
		" COUNT(s.id) FROM packs p LEFT JOIN stickers s ON s.pack_id = p.id"
		" WHERE p.id = :key OR p.name = :key COLLATE NOCASE"
		" GROUP BY p.id LIMIT 1"));
	if (!reader) {
		return std::nullopt;
	}
	reader->bindValues({ { QStringLiteral(":key"), key } });
	if (!reader->next()) {
		return std::nullopt;
	}
	StickerPackInfo pack;
	pack.id = reader->value(0).toString();
	pack.name = reader->value(1).toString();
	pack.title = reader->value(2).toString();
	pack.description = reader->value(3).toString();
	pack.author = reader->value(4).toString();
	pack.updatedAtMs = reader->value(5).toLongLong();
	pack.stickerCount = reader->value(6).toInt();
	return pack;
}

QVector<StickerInfo> StickerPackService::packStickers(
	const QString& packId) const {
	QVector<StickerInfo> result;
	SQLiteConnection* db = connection();
	if (!db || packId.isEmpty()) {
		return result;
	}
	auto reader = db->prepare(QStringLiteral(
		"SELECT id, pack_id, name, emoji, media_hash, width, height, sort_order"
		" FROM stickers WHERE pack_id = :pack"
		" ORDER BY sort_order ASC, name COLLATE NOCASE ASC"));
	if (!reader) {
		return result;
	}
	reader->bindValues({ { QStringLiteral(":pack"), packId } });
	while (reader->next()) {
		StickerInfo item;
		item.id = reader->value(0).toString();
		item.packId = reader->value(1).toString();
		item.name = reader->value(2).toString();
		item.emoji = reader->value(3).toString();
		item.mediaHash = reader->value(4).toString();
		item.width = reader->value(5).toInt();
		item.height = reader->value(6).toInt();
		item.sortOrder = reader->value(7).toInt();
		result.append(item);
	}
	return result;
}

QString StickerPackService::createPack(const QString& name, const QString& title,
	const QString& description, QString* error) {
	const QString cleanName = name.trimmed();
	if (!isValidPackName(cleanName)) {
		setError(error, QStringLiteral(
			"Код пака: 1–48 символов (латиница, цифры, _), без пробелов — "
			"он входит в токен :код/стикер:."));
		return {};
	}
	SQLiteConnection* db = connection();
	if (!db) {
		setError(error, QStringLiteral("База стикеров stickers недоступна."));
		return {};
	}
	if (findPack(cleanName)) {
		setError(error, QStringLiteral("Пак с кодом «%1» уже существует.").arg(cleanName));
		return {};
	}

	const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	auto statement = db->prepare(QStringLiteral(
		"INSERT INTO packs (id, name, title, description, author, created_at,"
		" updated_at) VALUES (:id, :name, :title, :desc, '', :now, :now)"));
	if (!statement) {
		setError(error, QStringLiteral("Не удалось подготовить вставку пака."));
		return {};
	}
	statement->bindValues({
		{ QStringLiteral(":id"), id },
		{ QStringLiteral(":name"), cleanName },
		{ QStringLiteral(":title"), title.trimmed().isEmpty() ? cleanName : title.trimmed() },
		{ QStringLiteral(":desc"), description.trimmed() },
		{ QStringLiteral(":now"), now },
	});
	if (!statement->exec()) {
		setError(error, QStringLiteral("Не удалось сохранить пак: %1").arg(db->lastError()));
		return {};
	}
	emit packsChanged();
	return id;
}

bool StickerPackService::savePack(const QString& packId, const QString& name,
	const QString& title, const QString& description,
	const QVector<StickerInfo>& stickers, QString* savedPackId,
	QString* error) {
	const QString cleanName = name.trimmed();
	if (!isValidPackName(cleanName)) {
		setError(error, QStringLiteral(
			"Код пака: 1–48 символов (латиница, цифры, _), без пробелов."));
		return false;
	}
	SQLiteConnection* db = connection();
	if (!db) {
		setError(error, QStringLiteral("База стикер-паков недоступна."));
		return false;
	}
	if (const auto existing = findPack(cleanName); existing && existing->id != packId) {
		setError(error, QStringLiteral("Пак с кодом «%1» уже существует в этой базе.")
			.arg(cleanName));
		return false;
	}
	if (!packId.isEmpty() && !findPack(packId)) {
		setError(error, QStringLiteral("Открытый пак больше не найден в базе."));
		return false;
	}
	if (!media) {
		setError(error, QStringLiteral("Медиа-хранилище недоступно."));
		return false;
	}

	QVector<StickerInfo> normalized;
	normalized.reserve(stickers.size());
	QSet<QString> usedNames;
	for (const auto& source : stickers) {
		if (source.mediaHash.isEmpty() || !media->has(source.mediaHash)) {
			setError(error, QStringLiteral("Картинка стикера «%1» отсутствует в медиа-хранилище.")
				.arg(source.name));
			return false;
		}
		QString candidate = sanitizeStickerName(source.name);
		int suffix = 2;
		while (usedNames.contains(candidate.toLower())) {
			const QString suffixText = QStringLiteral("_%1").arg(suffix++);
			candidate = sanitizeStickerName(source.name).left(48 - suffixText.size())
				+ suffixText;
		}
		usedNames.insert(candidate.toLower());

		StickerInfo item = source;
		item.name = candidate;
		if (item.id.isEmpty()) {
			item.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
		}
		normalized.append(item);
	}

	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	const QString id = packId.isEmpty()
		? QUuid::createUuid().toString(QUuid::WithoutBraces) : packId;

	if (!db->beginTransaction()) {
		setError(error, QStringLiteral("Не удалось начать транзакцию сохранения: %1")
			.arg(db->lastError()));
		return false;
	}

	bool ok = false;
	if (packId.isEmpty()) {
		auto insert = db->prepare(QStringLiteral(
			"INSERT INTO packs (id, name, title, description, author, created_at,"
			" updated_at) VALUES (:id, :name, :title, :desc, '', :now, :now)"));
		ok = insert != nullptr;
		if (ok) {
			insert->bindValues({
				{ QStringLiteral(":id"), id },
				{ QStringLiteral(":name"), cleanName },
				{ QStringLiteral(":title"), title.trimmed().isEmpty() ? cleanName : title.trimmed() },
				{ QStringLiteral(":desc"), description.trimmed() },
				{ QStringLiteral(":now"), now },
			});
			ok = insert->exec();
		}
	}
	else {
		auto update = db->prepare(QStringLiteral(
			"UPDATE packs SET name = :name, title = :title, description = :desc,"
			" updated_at = :now WHERE id = :id"));
		ok = update != nullptr;
		if (ok) {
			update->bindValues({
				{ QStringLiteral(":name"), cleanName },
				{ QStringLiteral(":title"), title.trimmed().isEmpty() ? cleanName : title.trimmed() },
				{ QStringLiteral(":desc"), description.trimmed() },
				{ QStringLiteral(":now"), now },
				{ QStringLiteral(":id"), id },
			});
			ok = update->exec();
		}
	}

	if (ok) {
		auto clear = db->prepare(QStringLiteral(
			"DELETE FROM stickers WHERE pack_id = :pack"));
		ok = clear != nullptr;
		if (ok) {
			clear->bindValues({ { QStringLiteral(":pack"), id } });
			ok = clear->exec();
		}
	}

	for (int index = 0; ok && index < normalized.size(); index++) {
		const auto& item = normalized.at(index);
		auto insert = db->prepare(QStringLiteral(
			"INSERT INTO stickers (id, pack_id, name, emoji, media_hash, width,"
			" height, sort_order, created_at) VALUES (:id, :pack, :name, :emoji,"
			" :hash, :w, :h, :ord, :now)"));
		if (!insert) {
			ok = false;
			break;
		}
		insert->bindValues({
			{ QStringLiteral(":id"), item.id },
			{ QStringLiteral(":pack"), id },
			{ QStringLiteral(":name"), item.name },
			{ QStringLiteral(":emoji"), item.emoji },
			{ QStringLiteral(":hash"), item.mediaHash },
			{ QStringLiteral(":w"), item.width },
			{ QStringLiteral(":h"), item.height },
			{ QStringLiteral(":ord"), index },
			{ QStringLiteral(":now"), now },
		});
		ok = insert->exec();
	}

	if (ok) {
		ok = db->commit();
	}
	if (!ok) {
		db->rollback();
		setError(error, QStringLiteral("Не удалось сохранить пак в базу: %1").arg(db->lastError()));
		return false;
	}

	if (savedPackId) {
		*savedPackId = id;
	}
	emit packsChanged();
	return true;
}

bool StickerPackService::updatePack(const QString& packId, const QString& name,
	const QString& title, const QString& description, QString* error) {
	const QString cleanName = name.trimmed();
	if (!isValidPackName(cleanName)) {
		setError(error, QStringLiteral(
			"Код пака: 1–48 символов (латиница, цифры, _), без пробелов."));
		return false;
	}
	SQLiteConnection* db = connection();
	if (!db || packId.isEmpty()) {
		setError(error, QStringLiteral("База стикеров недоступна или пак не выбран."));
		return false;
	}
	if (const auto other = findPack(cleanName); other && other->id != packId) {
		setError(error, QStringLiteral("Пак с кодом «%1» уже существует.").arg(cleanName));
		return false;
	}
	auto statement = db->prepare(QStringLiteral(
		"UPDATE packs SET name = :name, title = :title, description = :desc,"
		" updated_at = :now WHERE id = :id"));
	if (!statement) {
		setError(error, QStringLiteral("Не удалось обновить пак."));
		return false;
	}
	statement->bindValues({
		{ QStringLiteral(":name"), cleanName },
		{ QStringLiteral(":title"), title.trimmed().isEmpty() ? cleanName : title.trimmed() },
		{ QStringLiteral(":desc"), description.trimmed() },
		{ QStringLiteral(":now"), QDateTime::currentMSecsSinceEpoch() },
		{ QStringLiteral(":id"), packId },
	});
	const bool ok = statement->exec();
	if (ok) {
		emit packsChanged();
	}
	return ok;
}

bool StickerPackService::removePack(const QString& packId, QString* error) {
	SQLiteConnection* db = connection();
	if (!db || packId.isEmpty()) {
		setError(error, QStringLiteral("Пак не выбран или база недоступна."));
		return false;
	}
	db->beginTransaction();
	auto removeStickers = db->prepare(QStringLiteral(
		"DELETE FROM stickers WHERE pack_id = :pack"));
	auto removePackStmt = db->prepare(QStringLiteral(
		"DELETE FROM packs WHERE id = :pack"));
	bool ok = removeStickers && removePackStmt;
	if (ok) {
		removeStickers->bindValues({ { QStringLiteral(":pack"), packId } });
		ok = removeStickers->exec();
		removePackStmt->bindValues({ { QStringLiteral(":pack"), packId } });
		ok = removePackStmt->exec() && ok;
	}
	if (ok) {
		ok = db->commit();
	}
	if (!ok) {
		db->rollback();
		setError(error, QStringLiteral("Не удалось удалить пак: %1").arg(db->lastError()));
		return false;
	}
	emit packsChanged();
	return true;
}

std::optional<StickerInfo> StickerPackService::addStickerFromFile(
	const QString& packId, const QString& filePath, const QString& name,
	QString* error) {
	const QByteArray data = readFileBytes(filePath, error);
	if (data.isEmpty()) {
		if (error && error->isEmpty()) {
			*error = QStringLiteral("Файл картинки пуст: %1").arg(filePath);
		}
		return std::nullopt;
	}
	const QString mime = CollabMediaStore::mimeForFile(filePath);
	QString baseName = name.trimmed();
	if (baseName.isEmpty()) {
		baseName = QFileInfo(filePath).completeBaseName();
	}
	return addStickerFromData(packId, data, mime, baseName, {}, error);
}

std::optional<StickerInfo> StickerPackService::addStickerFromData(
	const QString& packId, const QByteArray& data, const QString& mime,
	const QString& name, const QString& emoji, QString* error) {
	SQLiteConnection* db = connection();
	if (!db || packId.isEmpty() || !findPack(packId)) {
		setError(error, QStringLiteral("Пак не найден или база недоступна."));
		return std::nullopt;
	}
	if (!media) {
		setError(error, QStringLiteral("Медиа-хранилище недоступно."));
		return std::nullopt;
	}
	const QImage image = decodeImage(data);
	if (image.isNull()) {
		setError(error, QStringLiteral("Файл не является поддерживаемой картинкой."));
		return std::nullopt;
	}
	const QString mediaHash = media->put(data, mime, 0, error);
	if (mediaHash.isEmpty()) {
		return std::nullopt;
	}
	const QString stickerName = uniqueStickerName(packId,
		sanitizeStickerName(name));
	const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);

	auto maxOrder = db->prepare(QStringLiteral(
		"SELECT COALESCE(MAX(sort_order), 0) + 1 FROM stickers WHERE pack_id = :pack"));
	int sortOrder = 0;
	if (maxOrder) {
		maxOrder->bindValues({ { QStringLiteral(":pack"), packId } });
		if (maxOrder->next()) {
			sortOrder = maxOrder->value(0).toInt();
		}
	}

	auto insert = db->prepare(QStringLiteral(
		"INSERT INTO stickers (id, pack_id, name, emoji, media_hash, width,"
		" height, sort_order, created_at) VALUES (:id, :pack, :name, :emoji,"
		" :hash, :w, :h, :ord, :now)"));
	if (!insert) {
		setError(error, QStringLiteral("Не удалось подготовить запись стикера."));
		return std::nullopt;
	}
	insert->bindValues({
		{ QStringLiteral(":id"), id },
		{ QStringLiteral(":pack"), packId },
		{ QStringLiteral(":name"), stickerName },
		{ QStringLiteral(":emoji"), emoji },
		{ QStringLiteral(":hash"), mediaHash },
		{ QStringLiteral(":w"), image.width() },
		{ QStringLiteral(":h"), image.height() },
		{ QStringLiteral(":ord"), sortOrder },
		{ QStringLiteral(":now"), QDateTime::currentMSecsSinceEpoch() },
	});
	if (!insert->exec()) {
		setError(error, QStringLiteral("Не удалось сохранить стикер: %1").arg(db->lastError()));
		return std::nullopt;
	}

	auto touchPack = db->prepare(QStringLiteral(
		"UPDATE packs SET updated_at = :now WHERE id = :pack"));
	if (touchPack) {
		touchPack->bindValues({
			{ QStringLiteral(":now"), QDateTime::currentMSecsSinceEpoch() },
			{ QStringLiteral(":pack"), packId },
		});
		touchPack->exec();
	}

	StickerInfo result;
	result.id = id;
	result.packId = packId;
	result.name = stickerName;
	result.emoji = emoji;
	result.mediaHash = mediaHash;
	result.width = image.width();
	result.height = image.height();
	result.sortOrder = sortOrder;
	emit packsChanged();
	return result;
}

QString StickerPackService::uniqueStickerName(const QString& packId,
	const QString& base) const {
	QSet<QString> taken;
	for (const auto& item : packStickers(packId)) {
		taken.insert(item.name.toLower());
	}
	if (!taken.contains(base.toLower())) {
		return base;
	}
	for (int suffix = 2; suffix < 100000; suffix++) {
		const QString candidate = QStringLiteral("%1_%2").arg(base).arg(suffix);
		if (!taken.contains(candidate.toLower())) {
			return candidate;
		}
	}
	return base + QLatin1Char('_')
		+ QString::number(QDateTime::currentMSecsSinceEpoch() % 100000);
}

bool StickerPackService::updateSticker(const QString& stickerId,
	const QString& name, const QString& emoji, QString* error) {
	SQLiteConnection* db = connection();
	const QString clean = sanitizeStickerName(name);
	if (!db || stickerId.isEmpty() || clean.isEmpty()) {
		setError(error, QStringLiteral("Некорректное имя стикера."));
		return false;
	}
	auto reader = db->prepare(QStringLiteral(
		"SELECT pack_id FROM stickers WHERE id = :id"));
	QString packId;
	if (reader) {
		reader->bindValues({ { QStringLiteral(":id"), stickerId } });
		if (reader->next()) {
			packId = reader->value(0).toString();
		}
	}
	if (packId.isEmpty()) {
		setError(error, QStringLiteral("Стикер не найден."));
		return false;
	}
	for (const auto& item : packStickers(packId)) {
		if (item.id != stickerId && item.name.compare(clean, Qt::CaseInsensitive) == 0) {
			setError(error, QStringLiteral("Стикер с именем «%1» уже есть в паке.").arg(clean));
			return false;
		}
	}
	auto update = db->prepare(QStringLiteral(
		"UPDATE stickers SET name = :name, emoji = :emoji WHERE id = :id"));
	if (!update) {
		return false;
	}
	update->bindValues({
		{ QStringLiteral(":name"), clean },
		{ QStringLiteral(":emoji"), emoji },
		{ QStringLiteral(":id"), stickerId },
	});
	const bool ok = update->exec();
	if (ok) {
		emit packsChanged();
	}
	return ok;
}

bool StickerPackService::removeSticker(const QString& stickerId, QString* error) {
	SQLiteConnection* db = connection();
	if (!db || stickerId.isEmpty()) {
		setError(error, QStringLiteral("Стикер не выбран."));
		return false;
	}
	auto remove = db->prepare(QStringLiteral(
		"DELETE FROM stickers WHERE id = :id"));
	if (!remove) {
		return false;
	}
	remove->bindValues({ { QStringLiteral(":id"), stickerId } });
	const bool ok = remove->exec();
	if (ok) {
		emit packsChanged();
	}
	return ok;
}

QString StickerPackService::markdownToken(const QString& packName,
	const QString& stickerName) {
	return QStringLiteral(":") + packName + QLatin1Char('/') + stickerName
		+ QLatin1Char(':');
}

std::optional<StickerInfo> StickerPackService::findSticker(
	const QString& token) const {
	QString clean = token.trimmed();
	if (clean.startsWith(QLatin1Char(':')) && clean.endsWith(QLatin1Char(':'))
		&& clean.size() >= 2) {
		clean = clean.mid(1, clean.size() - 2);
	}
	SQLiteConnection* db = connection();
	if (!db || clean.isEmpty()) {
		return std::nullopt;
	}

	QString hash;
	if (clean.contains(QLatin1Char('/'))) {
		const QString packPart = clean.section(QLatin1Char('/'), 0, 0);
		const QString namePart = clean.section(QLatin1Char('/'), 1);
		auto reader = db->prepare(QStringLiteral(
			"SELECT s.media_hash FROM stickers s JOIN packs p ON p.id = s.pack_id"
			" WHERE (p.name = :pack OR p.id = :pack) AND s.name = :name LIMIT 1"));
		if (reader) {
			reader->bindValues({
				{ QStringLiteral(":pack"), packPart },
				{ QStringLiteral(":name"), namePart },
			});
			if (reader->next()) {
				hash = reader->value(0).toString();
			}
		}
	}
	else {
		auto reader = db->prepare(QStringLiteral(
			"SELECT s.media_hash FROM stickers s JOIN packs p ON p.id = s.pack_id"
			" WHERE s.name = :name OR s.emoji = :name"
			" ORDER BY p.updated_at DESC LIMIT 1"));
		if (reader) {
			reader->bindValues({ { QStringLiteral(":name"), clean } });
			if (reader->next()) {
				hash = reader->value(0).toString();
			}
		}
	}
	if (hash.isEmpty()) {
		return std::nullopt;
	}
	StickerInfo result;
	result.name = clean.section(QLatin1Char('/'), -1);
	result.mediaHash = hash;
	return result;
}

QByteArray StickerPackService::stickerData(const QString& token) const {
	if (!media) {
		return {};
	}
	const auto sticker = findSticker(token);
	return sticker ? media->get(sticker->mediaHash) : QByteArray();
}

QPixmap StickerPackService::stickerPixmap(const QString& token) const {
	QPixmap pixmap;
	const QByteArray data = stickerData(token);
	if (!data.isEmpty()) {
		pixmap.loadFromData(data);
	}
	return pixmap;
}

bool StickerPackService::exportPack(const QString& packId,
	const QString& zipPath, QString* error) const {
	const auto pack = findPack(packId);
	if (!pack) {
		setError(error, QStringLiteral("Пак не найден."));
		return false;
	}
	return exportStickerItems(pack->name, pack->title, pack->description,
		packStickers(packId), zipPath, error);
}

bool StickerPackService::exportStickerItems(const QString& packName,
	const QString& title, const QString& description,
	const QVector<StickerInfo>& stickers, const QString& zipPath,
	QString* error) const {
	if (!media) {
		setError(error, QStringLiteral("Медиа-хранилище недоступно."));
		return false;
	}
	QHash<QString, ZipArchive::Entry> mediaFiles;
	QJsonArray stickersJson;
	for (const auto& sticker : stickers) {
		const QByteArray bytes = media->get(sticker.mediaHash);
		if (bytes.isEmpty()) {
			continue;
		}
		QString mime = QMimeDatabase().mimeTypeForData(bytes).name();
		if (const auto info = media->info(sticker.mediaHash)) {
			mime = info->mime;
		}
		const QString ext = packExtensionForMime(mime);
		const QString fileName = QStringLiteral("media/%1.%2")
			.arg(sticker.mediaHash, ext);
		mediaFiles.insert(fileName, { fileName, bytes });

		QJsonObject item;
		item.insert(QStringLiteral("name"), sticker.name);
		item.insert(QStringLiteral("emoji"), sticker.emoji);
		item.insert(QStringLiteral("file"), fileName);
		item.insert(QStringLiteral("mime"), mime);
		item.insert(QStringLiteral("width"), sticker.width);
		item.insert(QStringLiteral("height"), sticker.height);
		stickersJson.append(item);
	}
	if (stickersJson.isEmpty()) {
		setError(error, QStringLiteral("В паке нет стикеров для экспорта."));
		return false;
	}

	QJsonObject manifest;
	manifest.insert(QStringLiteral("format"), QString::fromLatin1(kArchiveFormat));
	manifest.insert(QStringLiteral("version"), 1);
	manifest.insert(QStringLiteral("name"), packName);
	manifest.insert(QStringLiteral("title"), title);
	manifest.insert(QStringLiteral("description"), description);
	manifest.insert(QStringLiteral("author"), QString());
	manifest.insert(QStringLiteral("stickers"), stickersJson);

	QVector<ZipArchive::Entry> entries;
	entries.append({ QStringLiteral("pack.json"),
		QJsonDocument(manifest).toJson(QJsonDocument::Indented) });
	for (const auto& entry : mediaFiles) {
		entries.append(entry);
	}
	return ZipArchive::write(zipPath, entries, error);
}

std::optional<QString> StickerPackService::importPack(const QString& zipPath,
	QString* error) {
	QVector<ZipArchive::Entry> entries;
	if (!ZipArchive::read(zipPath, &entries, error)) {
		return std::nullopt;
	}
	QHash<QString, QByteArray> files;
	for (const auto& entry : entries) {
		files.insert(entry.name, entry.data);
	}
	const QByteArray manifestBytes = files.value(QStringLiteral("pack.json"));
	const QJsonDocument doc = QJsonDocument::fromJson(manifestBytes);
	if (!doc.isObject()) {
		setError(error, QStringLiteral("В архиве нет манифеста pack.json."));
		return std::nullopt;
	}
	const QJsonObject root = doc.object();
	const QString format = root.value(QStringLiteral("format")).toString();
	if (!format.isEmpty() && format != QLatin1String(kArchiveFormat)) {
		setError(error, QStringLiteral("Неизвестный формат стикер-пака."));
		return std::nullopt;
	}
	const QJsonArray list = root.value(QStringLiteral("stickers")).toArray();
	if (list.isEmpty()) {
		setError(error, QStringLiteral("В архиве нет стикеров."));
		return std::nullopt;
	}

	QString baseName = root.value(QStringLiteral("name")).toString().trimmed();
	baseName.remove(QRegularExpression(QStringLiteral("[^A-Za-z0-9_]")));
	if (!isValidPackName(baseName)) {
		baseName = QStringLiteral("pack");
	}
	QString packName = baseName;
	for (int index = 2; findPack(packName) && index < 10000; index++) {
		packName = QStringLiteral("%1_%2").arg(baseName.left(42)).arg(index);
	}

	const QString title = root.value(QStringLiteral("title")).toString().trimmed();
	const QString id = createPack(packName, title.isEmpty() ? packName : title,
		root.value(QStringLiteral("description")).toString(), error);
	if (id.isEmpty()) {
		return std::nullopt;
	}

	int added = 0;
	for (const auto& value : list) {
		const QJsonObject item = value.toObject();
		const QByteArray bytes = files.value(item.value(QStringLiteral("file")).toString());
		if (bytes.isEmpty()) {
			continue;
		}
		QString mime = item.value(QStringLiteral("mime")).toString();
		if (mime.isEmpty()) {
			mime = QMimeDatabase().mimeTypeForData(bytes).name();
		}
		const auto sticker = addStickerFromData(id, bytes, mime,
			item.value(QStringLiteral("name")).toString(),
			item.value(QStringLiteral("emoji")).toString(), nullptr);
		if (sticker) {
			added++;
		}
	}
	if (added == 0) {
		removePack(id, nullptr);
		setError(error, QStringLiteral("Не удалось прочитать ни одного стикера из архива."));
		return std::nullopt;
	}
	emit packsChanged();
	return id;
}
