#include "Content/CollabModule/services/sticker_pack_service.h"

#include "Content/CollabModule/storage/collab_media_store.h"
#include "Content/CollabModule/storage/zip_archive.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"

#include <QDateTime>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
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

QString sha256Hex(const QByteArray& data) {
	return QString::fromLatin1(QCryptographicHash::hash(data,
		QCryptographicHash::Sha256).toHex());
}

bool isHex64(const QString& hash) {
	if (hash.size() != 64) {
		return false;
	}
	for (const QChar ch : hash) {
		if (!((ch >= QLatin1Char('0') && ch <= QLatin1Char('9'))
			|| (ch >= QLatin1Char('a') && ch <= QLatin1Char('f'))
			|| (ch >= QLatin1Char('A') && ch <= QLatin1Char('F')))) {
			return false;
		}
	}
	return true;
}

QString mimeForStickerFile(const QString& path) {
	const QString suffix = QFileInfo(path).suffix().toLower();
	static const QHash<QString, QString> known = {
		{ QStringLiteral("gif"), QStringLiteral("image/gif") },
		{ QStringLiteral("png"), QStringLiteral("image/png") },
		{ QStringLiteral("jpg"), QStringLiteral("image/jpeg") },
		{ QStringLiteral("jpeg"), QStringLiteral("image/jpeg") },
		{ QStringLiteral("webp"), QStringLiteral("image/webp") },
		{ QStringLiteral("bmp"), QStringLiteral("image/bmp") },
		{ QStringLiteral("svg"), QStringLiteral("image/svg+xml") },
		{ QStringLiteral("mp4"), QStringLiteral("video/mp4") },
		{ QStringLiteral("m4v"), QStringLiteral("video/mp4") },
		{ QStringLiteral("webm"), QStringLiteral("video/webm") },
		{ QStringLiteral("mkv"), QStringLiteral("video/x-matroska") },
		{ QStringLiteral("mov"), QStringLiteral("video/quicktime") },
	};
	if (const auto it = known.constFind(suffix); it != known.constEnd()) {
		return it.value();
	}
	const QString detected = QMimeDatabase().mimeTypeForFile(path).name();
	return detected.isEmpty() ? QStringLiteral("application/octet-stream") : detected;
}

QString extensionForStickerMime(const QString& mime) {
	static const QHash<QString, QString> map = {
		{ QStringLiteral("image/png"), QStringLiteral("png") },
		{ QStringLiteral("image/jpeg"), QStringLiteral("jpg") },
		{ QStringLiteral("image/gif"), QStringLiteral("gif") },
		{ QStringLiteral("image/webp"), QStringLiteral("webp") },
		{ QStringLiteral("image/bmp"), QStringLiteral("bmp") },
		{ QStringLiteral("image/svg+xml"), QStringLiteral("svg") },
		{ QStringLiteral("video/mp4"), QStringLiteral("mp4") },
		{ QStringLiteral("video/webm"), QStringLiteral("webm") },
		{ QStringLiteral("video/x-matroska"), QStringLiteral("mkv") },
		{ QStringLiteral("video/quicktime"), QStringLiteral("mov") },
	};
	return map.value(mime, QStringLiteral("bin"));
}

QByteArray readFileBytes(const QString& path, QString* error) {
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		setError(error, QStringLiteral("Не удалось прочитать файл %1.").arg(path));
		return {};
	}
	return file.readAll();
}

StickerInfo readStickerRow(SQLiteReader& reader, bool includeData) {
	StickerInfo s;
	s.id = reader.value(0).toString();
	s.packId = reader.value(1).toString();
	s.name = reader.value(2).toString();
	s.emoji = reader.value(3).toString();
	s.mediaHash = reader.value(4).toString();
	s.mime = reader.value(5).toString();
	s.width = reader.value(6).toInt();
	s.height = reader.value(7).toInt();
	s.durationMs = reader.value(8).toLongLong();
	s.sortOrder = reader.value(9).toInt();
	if (includeData) {
		s.data = reader.value(10).toByteArray();
	}
	return s;
}

QString stickerColumns(bool includeData) {
	return QStringLiteral("id, pack_id, name, emoji, media_hash, mime, width,"
		" height, duration_ms, sort_order") + (includeData ? QStringLiteral(", data")
		: QString());
}

} // namespace

const char* StickerPackService::kDownloadsPackId = "downloads";

StickerPackService::StickerPackService(DatabasesService* databases,
	CollabMediaStore* legacyMediaStore, QObject* parent, const QString& databasePath)
	: QObject(parent)
	, databases(databases)
	, legacyMedia(legacyMediaStore)
	, targetPath(databasePath) {
	if (legacyMediaStore) {
		legacyLookup = [store = legacyMediaStore](const QString& hash) {
			return store->get(hash);
		};
	}
}

StickerPackService::~StickerPackService() = default;

void StickerPackService::setMediaStore(CollabMediaStore* store) {
	legacyMedia = store;
	if (store) {
		legacyLookup = [store](const QString& hash) {
			return store->get(hash);
		};
		backfillChecked = false;
	}
	else {
		legacyLookup = {};
	}
}

CollabMediaStore* StickerPackService::mediaStore() const {
	return legacyMedia;
}

SQLiteConnection* StickerPackService::connection() const {
	if (!databases) {
		return nullptr;
	}
	SQLiteConnection* db = targetPath.isEmpty()
		? databases->connection(QStringLiteral("stickers"))
		: databases->connection(QStringLiteral("stickers"), targetPath);
	if (db && !backfillChecked) {
		backfillChecked = true;
		backfillLegacyBlobs(db);
	}
	return db;
}

void StickerPackService::backfillLegacyBlobs(SQLiteConnection* db) const {
	if (!db || !legacyLookup) {
		return;
	}
	QVector<QPair<QString, QString>> missing;
	{
		auto reader = db->executeQuery(QStringLiteral(
			"SELECT id, media_hash FROM stickers WHERE data IS NULL OR length(data) = 0"));
		if (reader) {
			while (reader->next()) {
				missing.append({ reader->value(0).toString(),
					reader->value(1).toString() });
			}
		}
	}
	if (missing.isEmpty()) {
		return;
	}
	for (const auto& [id, oldHash] : missing) {
		const QByteArray bytes = legacyLookup(oldHash);
		if (bytes.isEmpty()) {
			continue;
		}
		QString mime = QMimeDatabase().mimeTypeForData(bytes).name();
		if (mime.isEmpty()) {
			mime = QStringLiteral("image/png");
		}
		const QImage image = QImage::fromData(bytes);
		auto update = db->prepare(QStringLiteral(
			"UPDATE stickers SET data = :data, mime = :mime, width = :w,"
			" height = :h, media_hash = :hash WHERE id = :id"));
		if (update) {
			update->bindValues({
				{ QStringLiteral(":data"), bytes },
				{ QStringLiteral(":mime"), mime },
				{ QStringLiteral(":w"), image.isNull() ? 0 : image.width() },
				{ QStringLiteral(":h"), image.isNull() ? 0 : image.height() },
				{ QStringLiteral(":hash"), oldHash.isEmpty() ? sha256Hex(bytes) : oldHash },
				{ QStringLiteral(":id"), id },
			});
			update->exec();
		}
	}
}

DatabasesService* StickerPackService::databasesService() const {
	return databases;
}

QString StickerPackService::databasePath() const {
	return targetPath;
}

void StickerPackService::setDatabasePath(const QString& path) {
	targetPath = path.trimmed();
	backfillChecked = false;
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

bool StickerPackService::isSupportedStickerFile(const QString& filePath) {
	const QString mime = mimeForStickerFile(filePath);
	return mime.startsWith(QStringLiteral("image/"))
		|| mime.startsWith(QStringLiteral("video/"));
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

QVector<StickerInfo> StickerPackService::packStickers(const QString& packId,
	bool includeData) const {
	QVector<StickerInfo> result;
	SQLiteConnection* db = connection();
	if (!db || packId.isEmpty()) {
		return result;
	}
	auto reader = db->prepare(QStringLiteral("SELECT ")
		+ stickerColumns(includeData) + QStringLiteral(
			" FROM stickers WHERE pack_id = :pack"
			" ORDER BY sort_order ASC, name COLLATE NOCASE ASC"));
	if (!reader) {
		return result;
	}
	reader->bindValues({ { QStringLiteral(":pack"), packId } });
	while (reader->next()) {
		result.append(readStickerRow(*reader, includeData));
	}
	return result;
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

	auto readMeta = [&](SQLiteReader& reader, const QString& innerToken) {
		StickerInfo s;
		s.id = reader.value(0).toString();
		s.packId = reader.value(1).toString();
		s.name = reader.value(2).toString();
		s.mediaHash = reader.value(3).toString();
		s.mime = reader.value(4).toString();
		if (innerToken.contains(QLatin1Char('/'))) {
			s.name = innerToken.section(QLatin1Char('/'), -1);
		}
		return s;
	};

	if (clean.contains(QLatin1Char('/'))) {
		const QString packPart = clean.section(QLatin1Char('/'), 0, 0);
		const QString namePart = clean.section(QLatin1Char('/'), 1);
		auto reader = db->prepare(QStringLiteral(
			"SELECT s.id, s.pack_id, s.name, s.media_hash, s.mime FROM stickers s"
			" JOIN packs p ON p.id = s.pack_id"
			" WHERE (p.name = :pack OR p.id = :pack) AND s.name = :name LIMIT 1"));
		if (reader) {
			reader->bindValues({
				{ QStringLiteral(":pack"), packPart },
				{ QStringLiteral(":name"), namePart },
			});
			if (reader->next()) {
				return readMeta(*reader, clean);
			}
		}
	}
	else {
		auto reader = db->prepare(QStringLiteral(
			"SELECT s.id, s.pack_id, s.name, s.media_hash, s.mime FROM stickers s"
			" JOIN packs p ON p.id = s.pack_id"
			" WHERE s.name = :name OR s.emoji = :name"
			" ORDER BY p.updated_at DESC LIMIT 1"));
		if (reader) {
			reader->bindValues({ { QStringLiteral(":name"), clean } });
			if (reader->next()) {
				return readMeta(*reader, clean);
			}
		}
	}
	return std::nullopt;
}

std::optional<StickerInfo> StickerPackService::stickerMedia(
	const QString& token) const {
	const auto meta = findSticker(token);
	if (!meta) {
		return std::nullopt;
	}
	SQLiteConnection* db = connection();
	if (!db) {
		return std::nullopt;
	}
	auto reader = db->prepare(QStringLiteral(
		"SELECT data, mime, width, height, duration_ms FROM stickers WHERE id = :id"));
	if (!reader) {
		return std::nullopt;
	}
	reader->bindValues({ { QStringLiteral(":id"), meta->id } });
	if (!reader->next()) {
		return std::nullopt;
	}
	StickerInfo result = *meta;
	result.data = reader->value(0).toByteArray();
	result.mime = reader->value(1).toString();
	result.width = reader->value(2).toInt();
	result.height = reader->value(3).toInt();
	result.durationMs = reader->value(4).toLongLong();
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

	QVector<StickerInfo> normalized;
	normalized.reserve(stickers.size());
	QSet<QString> usedNames;
	for (const auto& source : stickers) {
		if (source.data.isEmpty()) {
			setError(error, QStringLiteral("Стикер «%1» не содержит данных медиа.")
				.arg(source.name));
			return false;
		}
		QString candidate = sanitizeStickerName(source.name);
		int suffix = 2;
		const QString base = candidate;
		while (usedNames.contains(candidate.toLower())) {
			const QString suffixText = QStringLiteral("_%1").arg(suffix++);
			candidate = base.left(48 - suffixText.size()) + suffixText;
		}
		usedNames.insert(candidate.toLower());

		StickerInfo item = source;
		item.name = candidate;
		item.mime = source.mime.isEmpty()
			? QMimeDatabase().mimeTypeForData(source.data).name() : source.mime;
		if (item.mime.isEmpty()) {
			item.mime = QStringLiteral("image/png");
		}
		if (item.mediaHash.isEmpty()) {
			item.mediaHash = sha256Hex(source.data);
		}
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
			" height, sort_order, created_at, mime, data, duration_ms, last_used_at)"
			" VALUES (:id, :pack, :name, :emoji, :hash, :w, :h, :ord, :now,"
			" :mime, :data, :dur, :now)"));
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
			{ QStringLiteral(":mime"), item.mime },
			{ QStringLiteral(":data"), item.data },
			{ QStringLiteral(":dur"), item.durationMs },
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
			*error = QStringLiteral("Файл стикера пуст: %1").arg(filePath);
		}
		return std::nullopt;
	}
	QString baseName = name.trimmed();
	if (baseName.isEmpty()) {
		baseName = QFileInfo(filePath).completeBaseName();
	}
	return addStickerFromData(packId, data, mimeForStickerFile(filePath),
		baseName, {}, error, 0);
}

std::optional<StickerInfo> StickerPackService::addStickerFromData(
	const QString& packId, const QByteArray& data, const QString& mime,
	const QString& name, const QString& emoji, QString* error, qint64 durationMs) {
	SQLiteConnection* db = connection();
	if (!db || packId.isEmpty() || !findPack(packId)) {
		setError(error, QStringLiteral("Пак не найден или база недоступна."));
		return std::nullopt;
	}
	if (data.isEmpty()) {
		setError(error, QStringLiteral("Файл стикера пуст."));
		return std::nullopt;
	}
	if (data.size() > kMaxStickerBytes) {
		setError(error, QStringLiteral("Стикер слишком большой (%1 МиБ при пределе %2 МиБ).")
			.arg(QString::number(data.size() / (1024.0 * 1024.0), 'f', 1),
				QString::number(kMaxStickerBytes / (1024.0 * 1024.0), 'f', 1)));
		return std::nullopt;
	}

	QString cleanMime = mime.trimmed().toLower();
	if (cleanMime.isEmpty() || cleanMime == QLatin1String("application/octet-stream")) {
		cleanMime = QMimeDatabase().mimeTypeForData(data).name();
	}
	int width = 0;
	int height = 0;
	if (cleanMime.startsWith(QStringLiteral("image/"))) {
		const QImage image = QImage::fromData(data);
		if (image.isNull() && cleanMime != QLatin1String("image/svg+xml")) {
			setError(error, QStringLiteral("Файл не является поддерживаемой картинкой."));
			return std::nullopt;
		}
		width = image.width();
		height = image.height();
	}
	else if (!cleanMime.startsWith(QStringLiteral("video/"))) {
		setError(error, QStringLiteral("Стикер должен быть картинкой, gif или видео."));
		return std::nullopt;
	}

	const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	const QString stickerName = uniqueStickerName(packId,
		sanitizeStickerName(name));
	const QString mediaHash = sha256Hex(data);
	const qint64 now = QDateTime::currentMSecsSinceEpoch();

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
		" height, sort_order, created_at, mime, data, duration_ms, last_used_at)"
		" VALUES (:id, :pack, :name, :emoji, :hash, :w, :h, :ord, :now,"
		" :mime, :data, :dur, :now)"));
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
		{ QStringLiteral(":w"), width },
		{ QStringLiteral(":h"), height },
		{ QStringLiteral(":ord"), sortOrder },
		{ QStringLiteral(":now"), now },
		{ QStringLiteral(":mime"), cleanMime },
		{ QStringLiteral(":data"), data },
		{ QStringLiteral(":dur"), durationMs },
	});
	if (!insert->exec()) {
		setError(error, QStringLiteral("Не удалось сохранить стикер: %1").arg(db->lastError()));
		return std::nullopt;
	}

	auto touchPack = db->prepare(QStringLiteral(
		"UPDATE packs SET updated_at = :now WHERE id = :pack"));
	if (touchPack) {
		touchPack->bindValues({
			{ QStringLiteral(":now"), now },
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
	result.mime = cleanMime;
	result.durationMs = durationMs;
	result.width = width;
	result.height = height;
	result.sortOrder = sortOrder;
	result.data = data;
	emit packsChanged();
	return result;
}

QString StickerPackService::uniqueStickerName(const QString& packId,
	const QString& base, const QString& excludeId) const {
	QSet<QString> taken;
	SQLiteConnection* db = connection();
	if (db) {
		auto reader = db->prepare(QStringLiteral(
			"SELECT name FROM stickers WHERE pack_id = :pack"));
		if (reader) {
			reader->bindValues({ { QStringLiteral(":pack"), packId } });
			while (reader->next()) {
				taken.insert(reader->value(0).toString().toLower());
			}
		}
	}
	(void)excludeId;
	if (!taken.contains(base.toLower())) {
		return base;
	}
	for (int suffix = 2; suffix < 100000; suffix++) {
		const QString suffixText = QStringLiteral("_%1").arg(suffix);
		const QString candidate = base.left(48 - suffixText.size()) + suffixText;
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
	if (!db || stickerId.isEmpty() || name.trimmed().isEmpty() || clean.isEmpty()) {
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

QString StickerPackService::ensureDownloadsPack() {
	SQLiteConnection* db = connection();
	if (!db) {
		return {};
	}
	{
		auto reader = db->prepare(QStringLiteral(
			"SELECT id FROM packs WHERE id = :id OR name = 'downloads' LIMIT 1"));
		if (reader) {
			reader->bindValues({ { QStringLiteral(":id"),
				QString::fromLatin1(kDownloadsPackId) } });
			if (reader->next()) {
				return reader->value(0).toString();
			}
		}
	}
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	auto insert = db->prepare(QStringLiteral(
		"INSERT INTO packs (id, name, title, description, author, created_at,"
		" updated_at) VALUES (:id, 'downloads', :title, :desc, '', :now, :now)"));
	if (!insert) {
		return {};
	}
	insert->bindValues({
		{ QStringLiteral(":id"), QString::fromLatin1(kDownloadsPackId) },
		{ QStringLiteral(":title"), QStringLiteral("Downloads") },
		{ QStringLiteral(":desc"), QStringLiteral("Стикеры, полученные от других пользователей") },
		{ QStringLiteral(":now"), now },
	});
	if (!insert->exec()) {
		return {};
	}
	emit packsChanged();
	return QString::fromLatin1(kDownloadsPackId);
}

std::optional<StickerInfo> StickerPackService::saveDownloadedSticker(
	const QByteArray& data, const QString& mime, const QString& name,
	const QString& emoji, qint64 durationMs, const QString& verifiedHash,
	QString* error) {
	SQLiteConnection* db = connection();
	if (!db) {
		setError(error, QStringLiteral("База стикер-паков недоступна."));
		return std::nullopt;
	}
	if (data.isEmpty() || data.size() > kMaxStickerBytes) {
		setError(error, QStringLiteral("Некорректный размер полученного стикера."));
		return std::nullopt;
	}

	// Хеш считается один раз при приёме; при дальнейших проверках дубликатов
	// используется индекс по столбцу media_hash (вычисление не повторяется).
	const QString hash = isHex64(verifiedHash)
		? verifiedHash.toLower() : sha256Hex(data);

	const QString downloadsId = ensureDownloadsPack();
	if (downloadsId.isEmpty()) {
		setError(error, QStringLiteral("Не удалось создать пак downloads."));
		return std::nullopt;
	}
	const qint64 now = QDateTime::currentMSecsSinceEpoch();

	// Дедупликация: тот же хеш в downloads уже есть — копию не создаём.
	{
		auto existing = db->prepare(QStringLiteral(
			"SELECT id, name FROM stickers WHERE pack_id = :pack"
			" AND media_hash = :hash LIMIT 1"));
		if (existing) {
			existing->bindValues({
				{ QStringLiteral(":pack"), downloadsId },
				{ QStringLiteral(":hash"), hash },
			});
			if (existing->next()) {
				const QString existingId = existing->value(0).toString();
				auto touch = db->prepare(QStringLiteral(
					"UPDATE stickers SET last_used_at = :now WHERE id = :id"));
				if (touch) {
					touch->bindValues({
						{ QStringLiteral(":now"), now },
						{ QStringLiteral(":id"), existingId },
					});
					touch->exec();
				}
				if (const auto full = stickerMedia(QStringLiteral("downloads/")
					+ existing->value(1).toString())) {
					return full;
				}
			}
		}
	}

	QString cleanMime = mime.trimmed().toLower();
	if (cleanMime.isEmpty()) {
		cleanMime = QMimeDatabase().mimeTypeForData(data).name();
	}
	int width = 0;
	int height = 0;
	if (cleanMime.startsWith(QStringLiteral("image/"))) {
		const QImage image = QImage::fromData(data);
		if (image.isNull() && cleanMime != QLatin1String("image/svg+xml")) {
			setError(error, QStringLiteral("Полученные байты не являются картинкой."));
			return std::nullopt;
		}
		width = image.width();
		height = image.height();
	}

	const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
	const QString stickerName = uniqueStickerName(downloadsId,
		sanitizeStickerName(name.isEmpty() ? QStringLiteral("sticker") : name));
	auto insert = db->prepare(QStringLiteral(
		"INSERT INTO stickers (id, pack_id, name, emoji, media_hash, width,"
		" height, sort_order, created_at, mime, data, duration_ms, last_used_at)"
		" VALUES (:id, :pack, :name, :emoji, :hash, :w, :h, 0, :now,"
		" :mime, :data, :dur, :now)"));
	if (!insert) {
		return std::nullopt;
	}
	insert->bindValues({
		{ QStringLiteral(":id"), id },
		{ QStringLiteral(":pack"), downloadsId },
		{ QStringLiteral(":name"), stickerName },
		{ QStringLiteral(":emoji"), emoji },
		{ QStringLiteral(":hash"), hash },
		{ QStringLiteral(":w"), width },
		{ QStringLiteral(":h"), height },
		{ QStringLiteral(":now"), now },
		{ QStringLiteral(":mime"), cleanMime },
		{ QStringLiteral(":data"), data },
		{ QStringLiteral(":dur"), durationMs },
	});
	if (!insert->exec()) {
		setError(error, QStringLiteral("Не удалось сохранить стикер в downloads: %1")
			.arg(db->lastError()));
		return std::nullopt;
	}

	// LRU-ограничение пака downloads: старые невостребованные стикеры
	// вытесняются, пользовательские паки не затрагиваются.
	{
		auto countReader = db->prepare(QStringLiteral(
			"SELECT COUNT(*) FROM stickers WHERE pack_id = :pack"));
		int count = 0;
		if (countReader) {
			countReader->bindValues({ { QStringLiteral(":pack"), downloadsId } });
			if (countReader->next()) {
				count = countReader->value(0).toInt();
			}
		}
		const int excess = count - kDownloadsMaxStickers;
		if (excess > 0) {
			auto oldOnes = db->prepare(QStringLiteral(
				"SELECT id FROM stickers WHERE pack_id = :pack"
				" ORDER BY last_used_at ASC LIMIT :lim"));
			QStringList idsToRemove;
			if (oldOnes) {
				oldOnes->bindValues({
					{ QStringLiteral(":pack"), downloadsId },
					{ QStringLiteral(":lim"), excess },
				});
				while (oldOnes->next()) {
					idsToRemove.append(oldOnes->value(0).toString());
				}
			}
			for (const auto& oldId : idsToRemove) {
				auto del = db->prepare(QStringLiteral(
					"DELETE FROM stickers WHERE id = :id"));
				if (del) {
					del->bindValues({ { QStringLiteral(":id"), oldId } });
					del->exec();
				}
			}
		}
	}

	emit packsChanged();
	StickerInfo result;
	result.id = id;
	result.packId = downloadsId;
	result.name = stickerName;
	result.emoji = emoji;
	result.mediaHash = hash;
	result.mime = cleanMime;
	result.durationMs = durationMs;
	result.width = width;
	result.height = height;
	result.data = data;
	return result;
}

QString StickerPackService::markdownToken(const QString& packName,
	const QString& stickerName) {
	return QStringLiteral(":") + packName + QLatin1Char('/') + stickerName
		+ QLatin1Char(':');
}

QByteArray StickerPackService::stickerData(const QString& token) const {
	if (const auto media = stickerMedia(token)) {
		return media->data;
	}
	return {};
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
		packStickers(packId, true), zipPath, error);
}

bool StickerPackService::exportStickerItems(const QString& packName,
	const QString& title, const QString& description,
	const QVector<StickerInfo>& stickers, const QString& zipPath,
	QString* error) const {
	QHash<QString, ZipArchive::Entry> mediaFiles;
	QJsonArray stickersJson;
	for (const auto& sticker : stickers) {
		const QByteArray bytes = !sticker.data.isEmpty()
			? sticker.data : stickerData(markdownToken(sticker.packId, sticker.name));
		if (bytes.isEmpty()) {
			continue;
		}
		QString mime = sticker.mime;
		if (mime.isEmpty()) {
			mime = QMimeDatabase().mimeTypeForData(bytes).name();
		}
		const QString hash = sticker.mediaHash.isEmpty()
			? sha256Hex(bytes) : sticker.mediaHash;
		const QString ext = extensionForStickerMime(mime);
		const QString fileName = QStringLiteral("media/%1.%2").arg(hash, ext);
		mediaFiles.insert(fileName, { fileName, bytes });

		QJsonObject item;
		item.insert(QStringLiteral("name"), sticker.name);
		item.insert(QStringLiteral("emoji"), sticker.emoji);
		item.insert(QStringLiteral("file"), fileName);
		item.insert(QStringLiteral("mime"), mime);
		item.insert(QStringLiteral("durationMs"), sticker.durationMs);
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
			item.value(QStringLiteral("emoji")).toString(), nullptr,
			item.value(QStringLiteral("durationMs")).toInteger(0));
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
