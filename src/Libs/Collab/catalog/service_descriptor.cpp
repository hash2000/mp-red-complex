#include "Libs/Collab/catalog/service_descriptor.h"

#include <algorithm>

#include <QJsonArray>

namespace {

constexpr int kMaxSuccessors = 128;
constexpr quint32 kMinParticipants = 2;
constexpr quint32 kMaxParticipants = 64;

bool fail(QString* error, const QString& message) {
	if (error) {
		*error = message;
	}
	return false;
}

QStringList stringsFromJson(const QJsonValue& value) {
	QStringList result;
	const auto array = value.toArray();
	result.reserve(array.size());
	for (const auto& entry : array) {
		const QString text = entry.toString();
		if (!text.isEmpty()) {
			result.append(text);
		}
	}
	return result;
}

} // namespace

QJsonObject ServiceDocument::toJson() const {
	QJsonObject object;
	object.insert(QStringLiteral("id"), id);
	object.insert(QStringLiteral("class"), documentClass);
	object.insert(QStringLiteral("title"), title);
	QJsonObject storage;
	storage.insert(QStringLiteral("kind"), storageKind);
	storage.insert(QStringLiteral("ref"), storageRef);
	object.insert(QStringLiteral("storage"), storage);
	return object;
}

std::optional<ServiceDocument> ServiceDocument::fromJson(const QJsonObject& object,
	QString* error) {
	ServiceDocument document;
	document.id = object.value(QStringLiteral("id")).toString();
	document.documentClass = object.value(QStringLiteral("class")).toString();
	document.title = object.value(QStringLiteral("title")).toString();
	const QJsonObject storage = object.value(QStringLiteral("storage")).toObject();
	document.storageKind = storage.value(QStringLiteral("kind")).toString();
	document.storageRef = storage.value(QStringLiteral("ref")).toString();

	if (document.id.trimmed().isEmpty()) {
		fail(error, QStringLiteral("У документа сервиса нет id."));
		return std::nullopt;
	}
	if (document.documentClass.trimmed().isEmpty()) {
		fail(error, QStringLiteral("У документа сервиса не задан класс."));
		return std::nullopt;
	}
	if (document.storageKind != QStringLiteral("file")
		&& document.storageKind != QStringLiteral("buffer")) {
		fail(error, QStringLiteral("У документа сервиса неизвестное хранилище: %1.")
			.arg(document.storageKind));
		return std::nullopt;
	}
	if (document.storageRef.trimmed().isEmpty()) {
		fail(error, QStringLiteral("У документа сервиса пустая ссылка на хранилище."));
		return std::nullopt;
	}
	return document;
}

QJsonObject ServiceSuccessor::toJson() const {
	QJsonObject object;
	object.insert(QStringLiteral("subject"), subject);
	object.insert(QStringLiteral("mode"), mode);
	object.insert(QStringLiteral("priority"), priority);
	object.insert(QStringLiteral("accepted"), accepted);
	return object;
}

ServiceSuccessor ServiceSuccessor::fromJson(const QJsonObject& object) {
	ServiceSuccessor successor;
	successor.subject = object.value(QStringLiteral("subject")).toString();
	successor.mode = object.value(QStringLiteral("mode")).toString() == QLatin1String("cold")
		? QStringLiteral("cold") : QStringLiteral("hot");
	successor.priority = object.value(QStringLiteral("priority")).toInt(0);
	successor.accepted = object.value(QStringLiteral("accepted")).toBool(false);
	return successor;
}

void ServiceAuthority::syncDeputiesFromSuccessors() {
	QVector<ServiceSuccessor> next;
	for (int i = 0; i < successors.size(); ++i) {
		const QString& subject = successors.at(i);
		if (subject.trimmed().isEmpty()) {
			continue;
		}
		bool found = false;
		for (const auto& existing : deputies) {
			if (existing.subject == subject) {
				ServiceSuccessor copy = existing;
				copy.priority = i;
				next.append(copy);
				found = true;
				break;
			}
		}
		if (!found) {
			next.append({ subject, QStringLiteral("hot"), i, false });
		}
	}
	deputies = next;
}

void ServiceAuthority::syncSuccessorsFromDeputies() {
	std::stable_sort(deputies.begin(), deputies.end(),
		[](const ServiceSuccessor& a, const ServiceSuccessor& b) {
			return a.priority < b.priority;
		});
	successors.clear();
	for (int i = 0; i < deputies.size(); ++i) {
		deputies[i].priority = i;
		if (!successors.contains(deputies[i].subject)) {
			successors.append(deputies[i].subject);
		}
	}
}

QJsonObject ServiceAuthority::toJson() const {
	ServiceAuthority copy = *this;
	if (copy.deputies.isEmpty() && !copy.successors.isEmpty()) {
		copy.syncDeputiesFromSuccessors();
	}
	else if (!copy.deputies.isEmpty()) {
		copy.syncSuccessorsFromDeputies();
	}
	QJsonObject object;
	object.insert(QStringLiteral("epoch"), QJsonValue(static_cast<qint64>(epoch)));
	object.insert(QStringLiteral("owner"), owner);
	if (!leader.isEmpty()) {
		object.insert(QStringLiteral("leader"), leader);
	}
	if (!endpoint.isEmpty()) {
		object.insert(QStringLiteral("endpoint"), endpoint);
	}
	QJsonArray detailed;
	for (const auto& deputy : copy.deputies) {
		detailed.append(deputy.toJson());
	}
	if (!detailed.isEmpty()) {
		object.insert(QStringLiteral("successorsDetailed"), detailed);
	}
	object.insert(QStringLiteral("successors"), QJsonArray::fromStringList(copy.successors));
	return object;
}

ServiceAuthority ServiceAuthority::fromJson(const QJsonObject& object) {
	ServiceAuthority authority;
	authority.epoch = static_cast<quint64>(
		qMax<qint64>(0, object.value(QStringLiteral("epoch")).toInteger(0)));
	authority.owner = object.value(QStringLiteral("owner")).toString();
	authority.leader = object.value(QStringLiteral("leader")).toString();
	authority.endpoint = object.value(QStringLiteral("endpoint")).toString();
	const QJsonArray detailed = object.value(QStringLiteral("successorsDetailed")).toArray();
	for (const auto& entry : detailed) {
		if (entry.isObject()) {
			const ServiceSuccessor successor = ServiceSuccessor::fromJson(entry.toObject());
			if (!successor.subject.isEmpty()) {
				authority.deputies.append(successor);
			}
		}
	}
	if (!authority.deputies.isEmpty()) {
		authority.syncSuccessorsFromDeputies();
	}
	else {
		authority.successors = stringsFromJson(object.value(QStringLiteral("successors")));
		authority.syncDeputiesFromSuccessors();
	}
	return authority;
}

QString servicePortModeName(ServicePortMode mode) {
	switch (mode) {
	case ServicePortMode::Inherit:
		return QStringLiteral("inherit");
	case ServicePortMode::Auto:
		return QStringLiteral("auto");
	case ServicePortMode::Fixed:
		return QStringLiteral("fixed");
	case ServicePortMode::Dedicated:
		return QStringLiteral("dedicated");
	}
	return QStringLiteral("inherit");
}

std::optional<ServicePortMode> servicePortModeFromName(const QString& name) {
	if (name == QStringLiteral("inherit")) {
		return ServicePortMode::Inherit;
	}
	if (name == QStringLiteral("auto")) {
		return ServicePortMode::Auto;
	}
	if (name == QStringLiteral("fixed")) {
		return ServicePortMode::Fixed;
	}
	if (name == QStringLiteral("dedicated")) {
		return ServicePortMode::Dedicated;
	}
	return std::nullopt;
}

QString serviceVisibilityName(ServiceVisibility visibility) {
	switch (visibility) {
	case ServiceVisibility::Listed:
		return QStringLiteral("listed");
	case ServiceVisibility::Private:
		return QStringLiteral("private");
	case ServiceVisibility::Invite:
		return QStringLiteral("invite");
	}
	return QStringLiteral("listed");
}

std::optional<ServiceVisibility> serviceVisibilityFromName(const QString& name) {
	if (name == QStringLiteral("listed")) {
		return ServiceVisibility::Listed;
	}
	if (name == QStringLiteral("private")) {
		return ServiceVisibility::Private;
	}
	if (name == QStringLiteral("invite")) {
		return ServiceVisibility::Invite;
	}
	return std::nullopt;
}

QString serviceTrustModeName(ServiceTrustMode mode) {
	switch (mode) {
	case ServiceTrustMode::Open:
		return QStringLiteral("open");
	case ServiceTrustMode::GuestRoom:
		return QStringLiteral("guest-room");
	case ServiceTrustMode::Approval:
		return QStringLiteral("approval");
	}
	return QStringLiteral("guest-room");
}

std::optional<ServiceTrustMode> serviceTrustModeFromName(const QString& name) {
	if (name == QStringLiteral("open")) {
		return ServiceTrustMode::Open;
	}
	if (name == QStringLiteral("guest-room")) {
		return ServiceTrustMode::GuestRoom;
	}
	if (name == QStringLiteral("approval")) {
		return ServiceTrustMode::Approval;
	}
	return std::nullopt;
}

bool ServiceDescriptor::validate(QString* error) const {
	if (id.trimmed().isEmpty()) {
		return fail(error, QStringLiteral("У сервиса нет id."));
	}
	if (kind.trimmed().isEmpty()) {
		return fail(error, QStringLiteral("У сервиса не задан вид."));
	}
	if (name.trimmed().isEmpty()) {
		return fail(error, QStringLiteral("У сервиса нет имени."));
	}
	if (owner.trimmed().isEmpty()) {
		return fail(error, QStringLiteral("У сервиса нет владельца."));
	}
	if (portMode == ServicePortMode::Fixed && port == 0) {
		return fail(error, QStringLiteral("Для фиксированного порта нужно значение 1–65535."));
	}
	if (maxParticipants < kMinParticipants || maxParticipants > kMaxParticipants) {
		return fail(error, QStringLiteral("Лимит участников сервиса должен быть 2–64."));
	}
	if (document.id.trimmed().isEmpty()) {
		return fail(error, QStringLiteral("У документа сервиса нет id."));
	}
	if (document.documentClass.trimmed().isEmpty()) {
		return fail(error, QStringLiteral("У документа сервиса не задан класс."));
	}
	if (document.storageKind != QStringLiteral("file")
		&& document.storageKind != QStringLiteral("buffer")) {
		return fail(error, QStringLiteral("У документа сервиса неизвестное хранилище: %1.")
			.arg(document.storageKind));
	}
	if (document.storageRef.trimmed().isEmpty()) {
		return fail(error, QStringLiteral("У документа сервиса пустая ссылка на хранилище."));
	}
	if (authority.successors.size() > kMaxSuccessors) {
		return fail(error, QStringLiteral("Слишком много заместителей сервиса (максимум %1).")
			.arg(kMaxSuccessors));
	}
	for (const auto& successor : authority.successors) {
		if (successor.trimmed().isEmpty()) {
			return fail(error, QStringLiteral("Пустой заместитель в списке сервиса."));
		}
	}
	return true;
}

QJsonObject ServiceDescriptor::toJson() const {
	QJsonObject object;
	object.insert(QStringLiteral("id"), id);
	object.insert(QStringLiteral("kind"), kind);
	object.insert(QStringLiteral("name"), name);
	object.insert(QStringLiteral("enabled"), enabled);
	object.insert(QStringLiteral("owner"), owner);
	object.insert(QStringLiteral("serverName"), serverName);
	object.insert(QStringLiteral("portMode"), servicePortModeName(portMode));
	object.insert(QStringLiteral("port"), static_cast<int>(port));
	object.insert(QStringLiteral("visibility"), serviceVisibilityName(visibility));
	object.insert(QStringLiteral("visibleInLobby"), visibleInLobby);
	object.insert(QStringLiteral("trustMode"), serviceTrustModeName(trustMode));
	object.insert(QStringLiteral("maxParticipants"),
		QJsonValue(static_cast<qint64>(maxParticipants)));
	object.insert(QStringLiteral("document"), document.toJson());
	object.insert(QStringLiteral("policyRevision"),
		QJsonValue(static_cast<qint64>(policyRevision)));
	object.insert(QStringLiteral("authority"), authority.toJson());
	object.insert(QStringLiteral("lobbyParticipants"),
		QJsonArray::fromStringList(lobbyParticipants));
	object.insert(QStringLiteral("revision"), QJsonValue(static_cast<qint64>(revision)));
	return object;
}

std::optional<ServiceDescriptor> ServiceDescriptor::fromJson(const QJsonObject& object,
	QString* error) {
	ServiceDescriptor descriptor;
	descriptor.id = object.value(QStringLiteral("id")).toString();
	descriptor.kind = object.value(QStringLiteral("kind"))
		.toString(QStringLiteral("document-room"));
	descriptor.name = object.value(QStringLiteral("name")).toString();
	descriptor.enabled = object.value(QStringLiteral("enabled")).toBool(false);
	descriptor.owner = object.value(QStringLiteral("owner")).toString();
	descriptor.serverName = object.value(QStringLiteral("serverName")).toString();

	const QJsonValue portModeValue = object.value(QStringLiteral("portMode"));
	if (!portModeValue.isUndefined()) {
		const auto mode = servicePortModeFromName(portModeValue.toString());
		if (!mode) {
			fail(error, QStringLiteral("Неизвестный режим порта сервиса: %1.")
				.arg(portModeValue.toString()));
			return std::nullopt;
		}
		descriptor.portMode = *mode;
	}

	const QJsonValue portValue = object.value(QStringLiteral("port"));
	if (!portValue.isUndefined() && !portValue.isDouble()) {
		fail(error, QStringLiteral("Порт сервиса должен быть числом."));
		return std::nullopt;
	}
	const int port = portValue.toInt(0);
	if (port < 0 || port > 65535) {
		fail(error, QStringLiteral("Некорректный порт сервиса."));
		return std::nullopt;
	}
	descriptor.port = static_cast<quint16>(port);

	const QJsonValue participantsValue = object.value(QStringLiteral("maxParticipants"));
	if (!participantsValue.isUndefined()) {
		if (!participantsValue.isDouble()) {
			fail(error, QStringLiteral("Лимит участников сервиса должен быть числом."));
			return std::nullopt;
		}
		const int participants = participantsValue.toInt(16);
		if (participants < static_cast<int>(kMinParticipants)
			|| participants > static_cast<int>(kMaxParticipants)) {
			fail(error, QStringLiteral("Лимит участников сервиса должен быть 2–64."));
			return std::nullopt;
		}
		descriptor.maxParticipants = static_cast<quint32>(participants);
	}

	const QJsonValue visibilityValue = object.value(QStringLiteral("visibility"));
	if (!visibilityValue.isUndefined()) {
		const auto visibility = serviceVisibilityFromName(visibilityValue.toString());
		if (!visibility) {
			fail(error, QStringLiteral("Неизвестная видимость сервиса: %1.")
				.arg(visibilityValue.toString()));
			return std::nullopt;
		}
		descriptor.visibility = *visibility;
	}

	const QJsonValue trustValue = object.value(QStringLiteral("trustMode"));
	if (!trustValue.isUndefined()) {
		const auto trust = serviceTrustModeFromName(trustValue.toString());
		if (!trust) {
			fail(error, QStringLiteral("Неизвестный режим доверия сервиса: %1.")
				.arg(trustValue.toString()));
			return std::nullopt;
		}
		descriptor.trustMode = *trust;
	}
	descriptor.visibleInLobby =
		object.value(QStringLiteral("visibleInLobby")).toBool(true);
	for (const auto& entry : object.value(QStringLiteral("lobbyParticipants"))
		.toArray()) {
		const QString name = entry.toString();
		if (!name.isEmpty()) {
			descriptor.lobbyParticipants.append(name);
		}
	}

	const QJsonValue documentValue = object.value(QStringLiteral("document"));
	if (!documentValue.isUndefined()) {
		if (!documentValue.isObject()) {
			fail(error, QStringLiteral("Документ сервиса должен быть объектом."));
			return std::nullopt;
		}
		const auto document = ServiceDocument::fromJson(
			documentValue.toObject(), error);
		if (!document) {
			return std::nullopt;
		}
		descriptor.document = *document;
	}
	else {
		// Старый формат: массив документов; новый формат хранит один.
		const QJsonValue legacy = object.value(QStringLiteral("documents"));
		if (legacy.isArray() && !legacy.toArray().isEmpty()) {
			const auto first = legacy.toArray().first();
			if (!first.isObject()) {
				fail(error, QStringLiteral("Документ сервиса должен быть объектом."));
				return std::nullopt;
			}
			const auto document = ServiceDocument::fromJson(
				first.toObject(), error);
			if (!document) {
				return std::nullopt;
			}
			descriptor.document = *document;
		}
	}

	const qint64 policyRevision = object.value(QStringLiteral("policyRevision")).toInteger(0);
	if (policyRevision < 0) {
		fail(error, QStringLiteral("Ревизия политики сервиса не может быть отрицательной."));
		return std::nullopt;
	}
	descriptor.policyRevision = static_cast<quint64>(policyRevision);

	descriptor.authority = ServiceAuthority::fromJson(
		object.value(QStringLiteral("authority")).toObject());

	const qint64 revision = object.value(QStringLiteral("revision")).toInteger(1);
	if (revision < 1) {
		fail(error, QStringLiteral("Ревизия сервиса должна быть положительной."));
		return std::nullopt;
	}
	descriptor.revision = static_cast<quint64>(revision);

	if (!descriptor.validate(error)) {
		return std::nullopt;
	}
	return descriptor;
}
