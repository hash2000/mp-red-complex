#include "Content/CollabModule/services/collab_names_service.h"

#include <QColor>
#include <QCryptographicHash>

#include <utility>

struct CollabNamesService::Private {
	std::unique_ptr<ICollabStorage> storage;
	QHash<QString, QString> aliasesMap;
	QHash<QString, QString> knownNames;
	QHash<QByteArray, QString> peerSubjects;
	mutable QString errorText;
};

CollabNamesService::CollabNamesService(std::unique_ptr<ICollabStorage> storage,
	QObject* parent)
	: QObject(parent)
	, d(std::make_unique<Private>()) {
	d->storage = std::move(storage);
	if (!d->storage) {
		return;
	}
	QString error;
	if (!d->storage->loadAliases(&d->aliasesMap, &error)) {
		d->errorText = error;
		d->aliasesMap.clear();
	}
}

CollabNamesService::~CollabNamesService() = default;

QString CollabNamesService::subjectForUser(const QString& userHash) {
	return QStringLiteral("user:%1").arg(userHash);
}

QString CollabNamesService::subjectForPeerId(const QByteArray& peerId) {
	return QStringLiteral("peer:%1").arg(QString::fromLatin1(peerId.toHex()));
}

QString CollabNamesService::subjectFor(const QByteArray& peerId,
	const QString& userHash) const {
	if (!userHash.isEmpty()) {
		return subjectForUser(userHash);
	}
	const auto known = d->peerSubjects.constFind(peerId);
	return known != d->peerSubjects.constEnd()
		? known.value() : subjectForPeerId(peerId);
}

QString CollabNamesService::subjectForPeer(const QByteArray& peerId) const {
	const auto known = d->peerSubjects.constFind(peerId);
	return known != d->peerSubjects.constEnd()
		? known.value() : subjectForPeerId(peerId);
}

void CollabNamesService::registerPeer(const QByteArray& peerId,
	const QString& userHash, const QString& displayName) {
	const QString peerSubject = subjectForPeerId(peerId);
	const QString oldSubject = d->peerSubjects.value(peerId, peerSubject);
	const QString newSubject = !userHash.isEmpty()
		? subjectForUser(userHash) : peerSubject;
	d->peerSubjects.insert(peerId, newSubject);

	// Псевдоним, поставленный до подтверждения личности, переносится на
	// user:<hash>, чтобы имя не пропало после рукопожатия.
	if (newSubject != oldSubject && !d->aliasesMap.contains(newSubject)) {
		const auto alias = d->aliasesMap.constFind(oldSubject);
		if (alias != d->aliasesMap.constEnd() && !alias.value().isEmpty()) {
			d->aliasesMap.insert(newSubject, alias.value());
			if (d->storage) {
				QString error;
				if (!d->storage->saveAlias(newSubject, alias.value(), &error)) {
					d->errorText = error;
				}
				else {
					// Старая запись peer:… больше не нужна: иначе в менеджере
					// остаётся дубль, а после перезапуска — два имени.
					d->storage->removeAlias(oldSubject, nullptr);
					d->aliasesMap.remove(oldSubject);
				}
			}
		}
	}
	if (!displayName.isEmpty()) {
		d->knownNames.insert(newSubject, displayName);
	}
}

QString CollabNamesService::alias(const QString& subject) const {
	return d->aliasesMap.value(subject);
}

QString CollabNamesService::displayName(const QString& subject,
	const QString& fallback) const {
	const QString local = d->aliasesMap.value(subject);
	if (!local.isEmpty()) {
		return local;
	}
	const QString known = d->knownNames.value(subject);
	if (!known.isEmpty()) {
		return known;
	}
	if (!fallback.isEmpty()) {
		return fallback;
	}
	return QStringLiteral("Участник %1").arg(shortSubject(subject));
}

QString CollabNamesService::canonicalName(const QString& subject,
	const QString& fallback) const {
	const QString known = d->knownNames.value(subject);
	if (!known.isEmpty()) {
		return known;
	}
	if (!fallback.isEmpty()) {
		return fallback;
	}
	return QStringLiteral("Участник %1").arg(shortSubject(subject));
}

QString CollabNamesService::displayNameForPeer(const QByteArray& peerId) const {
	return displayName(subjectForPeer(peerId));
}

QString CollabNamesService::colorForSubject(const QString& subject) const {
	const QByteArray hash = QCryptographicHash::hash(subject.toUtf8(),
		QCryptographicHash::Sha1);
	const int hue = hash.size() >= 2
		? ((static_cast<quint8>(hash.at(0)) << 8)
			| static_cast<quint8>(hash.at(1))) % 360
		: 210;
	return QColor::fromHsv(hue, 170, 230).name();
}

bool CollabNamesService::setAlias(const QString& subject, const QString& alias,
	QString* error) {
	d->errorText.clear();
	if (error) {
		error->clear();
	}
	const QString trimmed = alias.trimmed();
	if (trimmed.isEmpty()) {
		return removeAlias(subject, error);
	}
	if (subject.trimmed().isEmpty()) {
		assignError(error, QStringLiteral("Не задан субъект локального имени."));
		return false;
	}
	if (d->storage && !d->storage->saveAlias(subject, trimmed, error)) {
		d->errorText = error ? *error : QStringLiteral("Не удалось сохранить локальное имя.");
		return false;
	}
	d->aliasesMap.insert(subject, trimmed);
	emit aliasesChanged();
	return true;
}

bool CollabNamesService::removeAlias(const QString& subject, QString* error) {
	d->errorText.clear();
	if (error) {
		error->clear();
	}
	if (d->storage && !d->storage->removeAlias(subject, error)) {
		d->errorText = error ? *error : QStringLiteral("Не удалось удалить локальное имя.");
		return false;
	}
	if (d->aliasesMap.remove(subject) > 0) {
		emit aliasesChanged();
	}
	return true;
}

bool CollabNamesService::clearAliases(QString* error) {
	d->errorText.clear();
	if (error) {
		error->clear();
	}
	const auto subjects = d->aliasesMap.keys();
	for (const auto& subject : subjects) {
		if (!removeAlias(subject, error)) {
			return false;
		}
	}
	return true;
}

QHash<QString, QString> CollabNamesService::aliases() const {
	return d->aliasesMap;
}

QVector<LocalAliasRecord> CollabNamesService::aliasRecords() const {
	QVector<LocalAliasRecord> records;
	if (d->storage) {
		QString error;
		if (!d->storage->loadAliasRecords(&records, &error)) {
			d->errorText = error;
		}
	}
	if (records.isEmpty() && !d->aliasesMap.isEmpty()) {
		for (auto it = d->aliasesMap.constBegin(); it != d->aliasesMap.constEnd();
			++it) {
			records.append({ it.key(), it.value(), 0 });
		}
	}
	for (auto& record : records) {
		const int colon = record.subject.indexOf(QLatin1Char(':'));
		record.kind = colon > 0 ? record.subject.left(colon) : QString();
		record.target = colon >= 0 ? record.subject.mid(colon + 1) : record.subject;
		record.canonicalName = canonicalName(record.subject);
	}
	return records;
}

void CollabNamesService::reload() {
	if (!d->storage) {
		return;
	}
	QHash<QString, QString> loaded;
	QString error;
	if (d->storage->loadAliases(&loaded, &error)) {
		d->aliasesMap = loaded;
		emit aliasesChanged();
	}
	else {
		d->errorText = error;
	}
}

QString CollabNamesService::lastError() const {
	return d->errorText;
}

QString CollabNamesService::shortSubject(const QString& subject) {
	const int colon = subject.indexOf(QLatin1Char(':'));
	const QString raw = colon >= 0 ? subject.mid(colon + 1) : subject;
	return raw.left(4) + QStringLiteral("…");
}

void CollabNamesService::assignError(QString* error, const QString& message) const {
	d->errorText = message;
	if (error) {
		*error = message;
	}
}
