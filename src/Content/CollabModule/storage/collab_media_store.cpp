#include "Content/CollabModule/storage/collab_media_store.h"

#include "Content/DatabaseModule/services/databases_service.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/EngineAbstractions/scripting/system_options/system_option.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QMimeDatabase>
#include <QMimeType>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>

namespace {

constexpr qint64 kLargeMemoryItemThreshold = 2LL * 1024 * 1024;
constexpr int kMaxMemoryEntries = 64;

void setError(QString* error, const QString& message) {
	if (error) {
		*error = message;
	}
}

QVariant globalOption(const std::shared_ptr<CommandContext>& context,
	const char* name, const QVariant& fallback) {
	if (context && context->hasVariable(QLatin1String(name))) {
		return context->variable(QLatin1String(name));
	}
	return fallback;
}

int widthFromBytes(const QByteArray& data) {
	QBuffer buffer;
	buffer.setData(data);
	buffer.open(QIODevice::ReadOnly);
	QImageReader reader(&buffer);
	return qMax(0, reader.size().width());
}

int heightFromBytes(const QByteArray& data) {
	QBuffer buffer;
	buffer.setData(data);
	buffer.open(QIODevice::ReadOnly);
	QImageReader reader(&buffer);
	return qMax(0, reader.size().height());
}

QString safeExtension(const QString& mime) {
	static const QHash<QString, QString> known = {
		{ QStringLiteral("video/mp4"), QStringLiteral("mp4") },
		{ QStringLiteral("video/webm"), QStringLiteral("webm") },
		{ QStringLiteral("video/x-matroska"), QStringLiteral("mkv") },
		{ QStringLiteral("video/quicktime"), QStringLiteral("mov") },
		{ QStringLiteral("video/x-msvideo"), QStringLiteral("avi") },
		{ QStringLiteral("image/gif"), QStringLiteral("gif") },
		{ QStringLiteral("image/png"), QStringLiteral("png") },
		{ QStringLiteral("image/jpeg"), QStringLiteral("jpg") },
		{ QStringLiteral("image/webp"), QStringLiteral("webp") },
		{ QStringLiteral("image/bmp"), QStringLiteral("bmp") },
	};
	if (const auto it = known.constFind(mime); it != known.constEnd()) {
		return it.value();
	}
	const QString suffix = QMimeDatabase().mimeTypeForName(mime).preferredSuffix();
	static const QRegularExpression alnum(QStringLiteral("^[a-z0-9]{1,8}$"));
	if (alnum.match(suffix.toLower()).hasMatch()) {
		return suffix.toLower();
	}
	return QStringLiteral("bin");
}

} // namespace

QJsonObject CollabMediaInfo::toJson() const {
	return QJsonObject{
		{ QStringLiteral("hash"), hash },
		{ QStringLiteral("mime"), mime },
		{ QStringLiteral("size"), size },
		{ QStringLiteral("width"), width },
		{ QStringLiteral("height"), height },
		{ QStringLiteral("durationMs"), durationMs },
	};
}

CollabMediaInfo CollabMediaInfo::fromJson(const QJsonObject& object) {
	CollabMediaInfo info;
	info.hash = object.value(QStringLiteral("hash")).toString();
	info.mime = object.value(QStringLiteral("mime")).toString();
	info.size = object.value(QStringLiteral("size")).toInteger();
	info.width = object.value(QStringLiteral("width")).toInt();
	info.height = object.value(QStringLiteral("height")).toInt();
	info.durationMs = object.value(QStringLiteral("durationMs")).toInteger();
	return info;
}

CollabMediaStore::CollabMediaStore(DatabasesService* databases,
	std::shared_ptr<CommandContext> globalContext, QObject* parent)
	: QObject(parent)
	, databases(databases)
	, globalContext(std::move(globalContext)) {
}

CollabMediaStore::~CollabMediaStore() = default;

QString CollabMediaStore::sourceForHash(const QString& hash) {
	return QString::fromLatin1(kSourcePrefix) + hash.toLower();
}

std::optional<QString> CollabMediaStore::hashFromSource(const QString& source) {
	const QString trimmed = source.trimmed();
	if (!trimmed.startsWith(QLatin1String(kSourcePrefix))) {
		return std::nullopt;
	}
	const QString hash = trimmed.mid(QString::fromLatin1(kSourcePrefix).size())
		.toLower();
	if (!isHexHash(hash)) {
		return std::nullopt;
	}
	return hash;
}

QString CollabMediaStore::hashForData(const QByteArray& data) {
	return QString::fromLatin1(QCryptographicHash::hash(data,
		QCryptographicHash::Sha256).toHex());
}

bool CollabMediaStore::isHexHash(const QString& hash) {
	if (hash.size() != 64) {
		return false;
	}
	for (const QChar ch : hash) {
		const bool digit = ch >= QLatin1Char('0') && ch <= QLatin1Char('9');
		const bool hex = (ch >= QLatin1Char('a') && ch <= QLatin1Char('f'))
			|| (ch >= QLatin1Char('A') && ch <= QLatin1Char('F'));
		if (!digit && !hex) {
			return false;
		}
	}
	return true;
}

QString CollabMediaStore::mimeForFile(const QString& filePath) {
	const QString suffix = QFileInfo(filePath).suffix().toLower();
	static const QHash<QString, QString> bySuffix = {
		{ QStringLiteral("mp4"), QStringLiteral("video/mp4") },
		{ QStringLiteral("m4v"), QStringLiteral("video/mp4") },
		{ QStringLiteral("webm"), QStringLiteral("video/webm") },
		{ QStringLiteral("mkv"), QStringLiteral("video/x-matroska") },
		{ QStringLiteral("mov"), QStringLiteral("video/quicktime") },
		{ QStringLiteral("avi"), QStringLiteral("video/x-msvideo") },
		{ QStringLiteral("wmv"), QStringLiteral("video/x-ms-wmv") },
		{ QStringLiteral("gif"), QStringLiteral("image/gif") },
		{ QStringLiteral("png"), QStringLiteral("image/png") },
		{ QStringLiteral("jpg"), QStringLiteral("image/jpeg") },
		{ QStringLiteral("jpeg"), QStringLiteral("image/jpeg") },
		{ QStringLiteral("webp"), QStringLiteral("image/webp") },
		{ QStringLiteral("bmp"), QStringLiteral("image/bmp") },
		{ QStringLiteral("svg"), QStringLiteral("image/svg+xml") },
	};
	if (const auto it = bySuffix.constFind(suffix); it != bySuffix.constEnd()) {
		return it.value();
	}
	const QString mime = QMimeDatabase().mimeTypeForFile(filePath).name();
	return mime.isEmpty() ? QStringLiteral("application/octet-stream") : mime;
}

bool CollabMediaStore::isImageMime(const QString& mime) {
	return mime.startsWith(QStringLiteral("image/"), Qt::CaseInsensitive);
}

bool CollabMediaStore::isVideoMime(const QString& mime) {
	return mime.startsWith(QStringLiteral("video/"), Qt::CaseInsensitive);
}

bool CollabMediaStore::isVideoFile(const QString& filePath) {
	const QString suffix = QFileInfo(filePath).suffix().toLower();
	static const QStringList videoSuffixes = {
		QStringLiteral("mp4"), QStringLiteral("m4v"), QStringLiteral("webm"),
		QStringLiteral("mkv"), QStringLiteral("avi"), QStringLiteral("mov"),
		QStringLiteral("wmv"), QStringLiteral("flv")
	};
	if (videoSuffixes.contains(suffix)) {
		return true;
	}
	return isVideoMime(QMimeDatabase().mimeTypeForFile(filePath).name());
}

bool CollabMediaStore::isImageFile(const QString& filePath) {
	const QString suffix = QFileInfo(filePath).suffix().toLower();
	static const QStringList imageSuffixes = {
		QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
		QStringLiteral("bmp"), QStringLiteral("gif"), QStringLiteral("webp"),
		QStringLiteral("svg"), QStringLiteral("ico"), QStringLiteral("avif")
	};
	if (imageSuffixes.contains(suffix)) {
		return true;
	}
	return QMimeDatabase().mimeTypeForFile(filePath).name()
		.startsWith(QStringLiteral("image/"));
}

qint64 CollabMediaStore::maxAttachmentBytes() const {
	return qMax<qint64>(1024, globalOption(globalContext,
		SystemOptions::kChatAttachmentMaxBytes,
		SystemOptions::kChatAttachmentMaxBytesDefault).toLongLong());
}

qint64 CollabMediaStore::maxCacheBytes() const {
	return qMax<qint64>(maxAttachmentBytes(), globalOption(globalContext,
		SystemOptions::kChatMediaMaxBytes,
		SystemOptions::kChatMediaMaxBytesDefault).toLongLong());
}

int CollabMediaStore::cacheDays() const {
	return qMax(1, globalOption(globalContext, SystemOptions::kChatMediaCacheDays,
		SystemOptions::kChatMediaCacheDaysDefault).toInt());
}

bool CollabMediaStore::autoDownload() const {
	return globalOption(globalContext, SystemOptions::kChatMediaAutoDownload,
		true).toBool();
}

QString CollabMediaStore::databaseAlias() const {
	const QString configured = globalOption(globalContext,
		SystemOptions::kChatMediaDbAlias,
		QString::fromLatin1(SystemOptions::kChatMediaDbAliasDefault)).toString().trimmed();
	return configured.isEmpty()
		? QString::fromLatin1(SystemOptions::kChatMediaDbAliasDefault) : configured;
}

void CollabMediaStore::ensurePlaintextDatabaseFile() const {
	if (!databases) {
		return;
	}
	const auto typeInfo = databases->databaseType(QStringLiteral("collab_media"));
	if (!typeInfo || typeInfo->encrypted) {
		return;
	}

	QStringList paths;
	const QString aliasPath = databases->databasePath(databaseAlias());
	if (!aliasPath.isEmpty()) {
		paths.append(aliasPath);
	}
	const QString defaultPath = databases->databasePath(
		QStringLiteral("collab_media"));
	if (!defaultPath.isEmpty() && !paths.contains(defaultPath)) {
		paths.append(defaultPath);
	}

	auto printInfo = [this](const QString& text) {
		if (globalContext && globalContext->commandController()) {
			globalContext->commandController()->print(text);
		}
	};
	auto printWarning = [this](const QString& text) {
		if (globalContext && globalContext->commandController()) {
			globalContext->commandController()->printWarning(text);
		}
	};

	for (const QString& path : paths) {
		if (!QFileInfo::exists(path)) {
			continue;
		}
		QFile probe(path);
		if (!probe.open(QIODevice::ReadOnly)) {
			continue;
		}
		const QByteArray header = probe.read(16);
		probe.close();
		// Файл новой или пустой базы уже открывается как есть; SQLCipher-файл
		// от прошлой версии типа с encrypted: true начинается не с сигнатуры.
		if (header.startsWith("SQLite format 3")) {
			continue;
		}

		const QString tmpPath = path + QStringLiteral(".plain.tmp");
		QFile::remove(tmpPath);
		bool exported = false;
		const QByteArray keyHex = databases->encryptionKeyHex();
		if (!keyHex.isEmpty()) {
			SQLiteConnection legacy;
			if (legacy.open(QStringLiteral("file=%1;token=%2;")
				.arg(path, QString::fromLatin1(keyHex)))) {
				const QString escapedTmp = QString(tmpPath).replace(
					QStringLiteral("'"), QStringLiteral("''"));
				const bool attached = legacy.execute(QStringLiteral(
					"ATTACH DATABASE '%1' AS plain KEY ''").arg(escapedTmp));
				exported = attached && legacy.execute(QStringLiteral(
					"SELECT sqlcipher_export('plain')"));
				if (exported) {
					legacy.execute(QStringLiteral("DETACH DATABASE plain"));
				}
			}
			legacy.close();
		}

		if (exported) {
			const QString backupPath = path + QStringLiteral(".encrypted.bak");
			QFile::remove(backupPath);
			if (QFile::rename(path, backupPath)
				&& QFile::rename(tmpPath, path)) {
				QFile::remove(path + QStringLiteral("-wal"));
				QFile::remove(path + QStringLiteral("-shm"));
				printInfo(QStringLiteral("Медиа-хранилище переведено в "
					"незашифрованный формат: %1").arg(path));
				continue;
			}
			QFile::remove(tmpPath);
		}

		// Если ключа нет (например, профиль default) или экспорт не удался,
		// откладываем старый файл в .encrypted.bak и создаём новую открытую базу.
		QFile::remove(tmpPath);
		const QString backupPath = path + QStringLiteral(".encrypted.bak");
		QFile::remove(backupPath);
		if (QFile::rename(path, backupPath)) {
			QFile::remove(path + QStringLiteral("-wal"));
			QFile::remove(path + QStringLiteral("-shm"));
			printWarning(QStringLiteral("Старая зашифрованная база медиа перенесена в %1; "
				"создана новая незашифрованная база.").arg(backupPath));
		}
	}
}

SQLiteConnection* CollabMediaStore::connection() const {
	if (!databases) {
		return nullptr;
	}
	if (!formatChecked) {
		ensurePlaintextDatabaseFile();
	}
	const QString alias = databaseAlias();
	SQLiteConnection* db = databases->connection(alias);
	if (!db && alias != QLatin1String(SystemOptions::kChatMediaDbAliasDefault)) {
		db = databases->connection(
			QString::fromLatin1(SystemOptions::kChatMediaDbAliasDefault));
	}
	if (db) {
		formatChecked = true;
	}
	else {
		// При следующем обращении повторим проверку формата файла (например,
		// после смены профиля или появления ключа для старого SQLCipher-файла).
		formatChecked = false;
	}
	return db;
}

QString CollabMediaStore::put(const QByteArray& data, const QString& mime,
	qint64 durationMs, QString* error) {
	if (data.isEmpty()) {
		setError(error, QStringLiteral("Медиафайл пуст."));
		return {};
	}
	if (data.size() > maxAttachmentBytes()) {
		setError(error, QStringLiteral("Файл слишком большой: %1 МиБ при лимите %2 МиБ.")
			.arg(QString::number(data.size() / (1024.0 * 1024.0), 'f', 1),
				QString::number(maxAttachmentBytes() / (1024.0 * 1024.0), 'f', 1)));
		return {};
	}

	const QString hash = hashForData(data);
	const QString effectiveMime = mime.isEmpty()
		? QStringLiteral("application/octet-stream") : mime;
	if (!memoryMimes.contains(hash)) {
		memoryMimes.insert(hash, effectiveMime);
	}
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	SQLiteConnection* db = connection();
	bool existed = memoryCache.contains(hash);
	if (!existed && db) {
		auto reader = db->prepare(QStringLiteral(
			"SELECT 1 FROM media_items WHERE hash = :hash"));
		if (reader) {
			reader->bindValues({ { QStringLiteral(":hash"), hash } });
			existed = reader->next();
		}
	}

	if (!existed) {
		if (db) {
			auto statement = db->prepare(QStringLiteral(
				"INSERT OR IGNORE INTO media_items"
				" (hash, mime, size, width, height, duration_ms, data, created_at,"
				" last_used_at) VALUES (:hash, :mime, :size, :width, :height,"
				" :duration, :data, :now, :now)"));
			bool inserted = statement != nullptr;
			if (inserted) {
				statement->bindValues({
					{ QStringLiteral(":hash"), hash },
					{ QStringLiteral(":mime"), effectiveMime },
					{ QStringLiteral(":size"), data.size() },
					{ QStringLiteral(":width"), widthFromBytes(data) },
					{ QStringLiteral(":height"), heightFromBytes(data) },
					{ QStringLiteral(":duration"), durationMs },
					{ QStringLiteral(":data"), data },
					{ QStringLiteral(":now"), now },
				});
				inserted = statement->exec();
			}
			if (!inserted) {
				setError(error, QStringLiteral("Не удалось записать медиа в базу %1: %2")
					.arg(databaseAlias(), db->lastError()));
				return {};
			}
		}
		else if (!warnedMemoryOnly) {
			warnedMemoryOnly = true;
			const QString message = QStringLiteral(
				"Медиа-хранилище %1 сейчас недоступно (нужен вход в профиль или ключ "
				"шифрования): до перезапуска изображения видны, но могут не сохраниться "
				"между сессиями.").arg(databaseAlias());
			qWarning() << message;
			if (globalContext && globalContext->commandController()) {
				globalContext->commandController()->printWarning(message);
			}
		}
		if (data.size() <= kLargeMemoryItemThreshold || !db
			|| memoryCache.size() < kMaxMemoryEntries) {
			memoryCache.insert(hash, data);
		}
		emit mediaAvailable(hash);
	}
	else {
		get(hash);
	}

	if (db) {
		auto touch = db->prepare(QStringLiteral(
			"UPDATE media_items SET last_used_at = :now WHERE hash = :hash"));
		if (touch) {
			touch->bindValues({
				{ QStringLiteral(":now"), now },
				{ QStringLiteral(":hash"), hash },
			});
			touch->exec();
		}
	}
	prune(hash);
	return hash;
}

QString CollabMediaStore::importFileSource(const QString& filePath,
	bool* isVideo, QString* error) {
	QFile file(filePath);
	if (!file.open(QIODevice::ReadOnly)) {
		setError(error, QStringLiteral("Не удалось открыть файл %1.").arg(filePath));
		return {};
	}
	const QByteArray bytes = file.readAll();
	const QString mime = mimeForFile(filePath);
	const bool video = isVideoMime(mime) || isVideoFile(filePath);
	if (isVideo) {
		*isVideo = video;
	}
	const QString hash = put(bytes, mime, 0, error);
	return hash.isEmpty() ? QString() : sourceForHash(hash);
}

QByteArray CollabMediaStore::get(const QString& hash) const {
	const QString key = hash.toLower();
	if (const auto it = memoryCache.constFind(key); it != memoryCache.constEnd()) {
		return it.value();
	}
	SQLiteConnection* db = connection();
	if (!db) {
		return {};
	}
	auto reader = db->prepare(QStringLiteral(
		"SELECT data FROM media_items WHERE hash = :hash"));
	if (!reader) {
		return {};
	}
	reader->bindValues({ { QStringLiteral(":hash"), key } });
	if (!reader->next()) {
		return {};
	}
	const QByteArray data = reader->value(0).toByteArray();
	if (data.size() <= kLargeMemoryItemThreshold) {
		memoryCache.insert(key, data);
	}
	auto touch = db->prepare(QStringLiteral(
		"UPDATE media_items SET last_used_at = :now WHERE hash = :hash"));
	if (touch) {
		touch->bindValues({
			{ QStringLiteral(":now"), QDateTime::currentMSecsSinceEpoch() },
			{ QStringLiteral(":hash"), key },
		});
		touch->exec();
	}
	return data;
}

QByteArray CollabMediaStore::dataForSource(const QString& source) const {
	const auto hash = hashFromSource(source);
	return hash ? get(*hash) : QByteArray();
}

bool CollabMediaStore::has(const QString& hash) const {
	const QString key = hash.toLower();
	if (memoryCache.contains(key)) {
		return true;
	}
	SQLiteConnection* db = connection();
	if (!db) {
		return false;
	}
	auto reader = db->prepare(QStringLiteral(
		"SELECT 1 FROM media_items WHERE hash = :hash"));
	if (!reader) {
		return false;
	}
	reader->bindValues({ { QStringLiteral(":hash"), key } });
	return reader->next();
}

std::optional<CollabMediaInfo> CollabMediaStore::info(const QString& hash) const {
	const QString key = hash.toLower();
	SQLiteConnection* db = connection();
	if (db) {
		auto reader = db->prepare(QStringLiteral(
			"SELECT hash, mime, size, width, height, duration_ms, created_at,"
			" last_used_at FROM media_items WHERE hash = :hash"));
		if (reader) {
			reader->bindValues({ { QStringLiteral(":hash"), key } });
			if (reader->next()) {
				CollabMediaInfo result;
				result.hash = reader->value(0).toString();
				result.mime = reader->value(1).toString();
				result.size = reader->value(2).toLongLong();
				result.width = reader->value(3).toInt();
				result.height = reader->value(4).toInt();
				result.durationMs = reader->value(5).toLongLong();
				result.createdAtMs = reader->value(6).toLongLong();
				result.lastUsedAtMs = reader->value(7).toLongLong();
				return result;
			}
		}
	}
	if (const auto it = memoryCache.constFind(key); it != memoryCache.constEnd()) {
		CollabMediaInfo result;
		result.hash = key;
		result.mime = memoryMimes.value(key,
			QStringLiteral("application/octet-stream"));
		result.size = it.value().size();
		return result;
	}
	return std::nullopt;
}

QVector<CollabMediaInfo> CollabMediaStore::attachmentsForText(
	const QString& text) const {
	QVector<CollabMediaInfo> result;
	for (const auto& hash : hashesInText(text)) {
		if (auto itemInfo = info(hash)) {
			result.append(*itemInfo);
		}
	}
	return result;
}

QVector<QString> CollabMediaStore::hashesInText(const QString& text) {
	QVector<QString> result;
	QSet<QString> seen;
	static const QRegularExpression pattern(QStringLiteral("media:([0-9a-fA-F]{64})"));
	auto it = pattern.globalMatch(text);
	while (it.hasNext()) {
		const QString hash = it.next().captured(1).toLower();
		if (!seen.contains(hash)) {
			seen.insert(hash);
			result.append(hash);
		}
	}
	return result;
}

QString CollabMediaStore::materializeFile(const QString& hash,
	const QString& fileName) const {
	const QString key = hash.toLower();
	const QByteArray data = get(key);
	if (data.isEmpty()) {
		return {};
	}
	QString mime = QStringLiteral("application/octet-stream");
	if (const auto itemInfo = info(key)) {
		mime = itemInfo->mime;
	}
	const QString baseDir = QDir(QStandardPaths::writableLocation(
		QStandardPaths::TempLocation)).filePath(QStringLiteral("redcomplex-media"));
	QString safeName = fileName;
	safeName.replace(QLatin1Char('\\'), QLatin1Char('/'));
	safeName = safeName.section(QLatin1Char('/'), -1).trimmed();
	safeName.remove(QRegularExpression(QStringLiteral("[<>:\"|?*\\x00-\\x1f]")));
	while (safeName.endsWith(QLatin1Char('.'))) {
		safeName.chop(1);
	}
	QString path;
	if (!safeName.isEmpty() && safeName != QLatin1String(".")
		&& safeName != QLatin1String("..")) {
		const QString subDir = QDir(baseDir).filePath(key);
		if (!QDir().mkpath(subDir)) {
			return {};
		}
		path = QDir(subDir).filePath(safeName);
	}
	else {
		if (!QDir().mkpath(baseDir)) {
			return {};
		}
		path = QDir(baseDir).filePath(key + QLatin1Char('.') + safeExtension(mime));
	}
	QFile file(path);
	if (file.exists() && file.size() == data.size()) {
		return path;
	}
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		return {};
	}
	if (file.write(data) != data.size()) {
		return {};
	}
	file.close();
	return path;
}

qint64 CollabMediaStore::totalStoredBytes() const {
	SQLiteConnection* db = connection();
	if (!db) {
		qint64 total = 0;
		for (const auto& bytes : memoryCache) {
			total += bytes.size();
		}
		return total;
	}
	auto reader = db->executeQuery(QStringLiteral(
		"SELECT COALESCE(SUM(size), 0) FROM media_items"));
	return reader && reader->next() ? reader->value(0).toLongLong() : 0;
}

void CollabMediaStore::prune(const QString& keepHash) {
	SQLiteConnection* db = connection();
	if (!db) {
		return;
	}
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	const qint64 minLastUsed = now - qint64(cacheDays()) * 24 * 60 * 60 * 1000;

	auto expired = db->prepare(QStringLiteral(
		"DELETE FROM media_items WHERE last_used_at < :min AND hash != :keep"));
	if (expired) {
		expired->bindValues({
			{ QStringLiteral(":min"), minLastUsed },
			{ QStringLiteral(":keep"), keepHash },
		});
		expired->exec();
	}

	qint64 total = totalStoredBytes();
	const qint64 limit = maxCacheBytes();
	if (total <= limit) {
		return;
	}

	auto candidates = db->prepare(QStringLiteral(
		"SELECT hash, size FROM media_items WHERE hash != :keep"
		" ORDER BY last_used_at ASC"));
	QVector<QPair<QString, qint64>> toRemove;
	if (candidates) {
		candidates->bindValues({ { QStringLiteral(":keep"), keepHash } });
		while (candidates->next() && total > limit) {
			const QString victim = candidates->value(0).toString();
			const qint64 size = candidates->value(1).toLongLong();
			toRemove.append({ victim, size });
			total -= size;
		}
	}
	for (const auto& [victim, size] : toRemove) {
		Q_UNUSED(size);
		auto remove = db->prepare(QStringLiteral(
			"DELETE FROM media_items WHERE hash = :hash"));
		if (remove) {
			remove->bindValues({ { QStringLiteral(":hash"), victim } });
			remove->exec();
		}
		memoryCache.remove(victim);
	}
}
