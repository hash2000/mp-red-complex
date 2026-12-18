#pragma once
#include "Content/CollabModule/storage/i_collab_storage.h"

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QString>

#include <memory>

/// Локальные имена участников: псевдонимы в профиле, подтверждённые имена
/// из карточки и имена из Hello. Псевдоним не уходит в сеть.
class CollabNamesService final : public QObject {
	Q_OBJECT

public:
	explicit CollabNamesService(std::unique_ptr<ICollabStorage> storage,
		QObject* parent = nullptr);
	~CollabNamesService() override;

	static QString subjectForUser(const QString& userHash);
	static QString subjectForPeerId(const QByteArray& peerId);

	QString subjectFor(const QByteArray& peerId, const QString& userHash) const;
	QString subjectForPeer(const QByteArray& peerId) const;
	void registerPeer(const QByteArray& peerId, const QString& userHash,
		const QString& displayName);

	QString alias(const QString& subject) const;
	QString displayName(const QString& subject,
		const QString& fallback = {}) const;
	/// Имя без локального псевдонима — только для исходящих сетевых данных.
	QString canonicalName(const QString& subject,
		const QString& fallback = {}) const;
	QString displayNameForPeer(const QByteArray& peerId) const;
	QString colorForSubject(const QString& subject) const;

	bool setAlias(const QString& subject, const QString& alias,
		QString* error = nullptr);
	bool removeAlias(const QString& subject, QString* error = nullptr);
	bool clearAliases(QString* error = nullptr);
	QHash<QString, QString> aliases() const;
	QVector<LocalAliasRecord> aliasRecords() const;
	void reload();
	QString lastError() const;

signals:
	void aliasesChanged();

private:
	static QString shortSubject(const QString& subject);
	void assignError(QString* error, const QString& message) const;

	struct Private;
	std::unique_ptr<Private> d;
};
