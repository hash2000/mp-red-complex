#pragma once
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <optional>

/// Документ, опубликованный сервисом.
struct ServiceDocument {
	QString id;
	QString documentClass;   ///< xtype класса документа, например collab-whiteboard
	QString title;
	QString storageKind;     ///< "file" или "buffer"
	QString storageRef;

	QJsonObject toJson() const;
	static std::optional<ServiceDocument> fromJson(const QJsonObject& object,
		QString* error = nullptr);
};

/// Режим порта сервиса. По умолчанию сервис идёт через порт узла.
enum class ServicePortMode {
	Inherit,
	Auto,
	Fixed,
	Dedicated,
};

/// Видимость сервиса в каталоге узла.
enum class ServiceVisibility {
	Listed,
	Private,
	Invite,
};

/// Как сервис принимает неизвестных участников.
enum class ServiceTrustMode {
	Open,       ///< сразу guest-права
	GuestRoom,  ///< ожидание подтверждения (по умолчанию)
	Approval,   ///< строгое подтверждение
};

struct ServiceSuccessor {
	QString subject;
	QString mode = QStringLiteral("hot");
	int priority = 0;
	bool accepted = false;

	QJsonObject toJson() const;
	static ServiceSuccessor fromJson(const QJsonObject& object);
};

/// Полномочия сервиса: эпоха, текущий ведущий (peerId), его endpoint, владелец
/// и упорядоченные по приоритету заместители.
struct ServiceAuthority {
	quint64 epoch = 0;
	QString owner;
	QString leader;
	QString endpoint;
	QStringList successors;
	QVector<ServiceSuccessor> deputies;

	void syncDeputiesFromSuccessors();
	void syncSuccessorsFromDeputies();

	QJsonObject toJson() const;
	static ServiceAuthority fromJson(const QJsonObject& object);
};

/// Описание сервиса узла: то, что видно в каталоге после рукопожатия.
struct ServiceDescriptor {
	QString id;
	QString kind = QStringLiteral("document-room");
	QString name;
	bool enabled = false;
	QString owner;
	/// Имя сервера (узла), к которому относится сервис.
	QString serverName;
	ServicePortMode portMode = ServicePortMode::Inherit;
	quint16 port = 0;
	ServiceVisibility visibility = ServiceVisibility::Listed;
	bool visibleInLobby = true;
	ServiceTrustMode trustMode = ServiceTrustMode::GuestRoom;
	/// Лимит участников комнаты, не путать с `collab.maxPeers`.
	quint32 maxParticipants = 16;
	ServiceDocument document;   ///< один сервис — один расшаренный документ
	quint64 policyRevision = 0;
	ServiceAuthority authority;
	QStringList lobbyParticipants;   ///< транзиентно для каталога/коридора
	quint64 revision = 1;

	bool validate(QString* error = nullptr) const;
	QJsonObject toJson() const;
	static std::optional<ServiceDescriptor> fromJson(const QJsonObject& object,
		QString* error = nullptr);
};

QString servicePortModeName(ServicePortMode mode);
std::optional<ServicePortMode> servicePortModeFromName(const QString& name);
QString serviceVisibilityName(ServiceVisibility visibility);
std::optional<ServiceVisibility> serviceVisibilityFromName(const QString& name);
QString serviceTrustModeName(ServiceTrustMode mode);
std::optional<ServiceTrustMode> serviceTrustModeFromName(const QString& name);
