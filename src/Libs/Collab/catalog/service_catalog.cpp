#include "Libs/Collab/catalog/service_catalog.h"

#include <QJsonArray>

namespace {

void fillEmptyChange(ServiceCatalogChange* change, quint64 revision) {
	if (!change) {
		return;
	}
	*change = ServiceCatalogChange{};
	change->previousRevision = revision;
	change->revision = revision;
}

} // namespace

bool ServiceCatalogChange::isEmpty() const {
	return added.isEmpty() && removed.isEmpty() && updated.isEmpty();
}

QJsonObject ServiceCatalogChange::toJson() const {
	QJsonObject object;
	object.insert(QStringLiteral("previousRevision"),
		QJsonValue(static_cast<qint64>(previousRevision)));
	object.insert(QStringLiteral("revision"), QJsonValue(static_cast<qint64>(revision)));
	object.insert(QStringLiteral("added"), QJsonArray::fromStringList(added));
	object.insert(QStringLiteral("removed"), QJsonArray::fromStringList(removed));
	object.insert(QStringLiteral("updated"), QJsonArray::fromStringList(updated));
	return object;
}

std::optional<ServiceCatalogChange> ServiceCatalogChange::fromJson(
	const QJsonObject& object, QString* error) {
	auto fail = [error](const QString& message) {
		if (error) {
			*error = message;
		}
	};

	ServiceCatalogChange change;
	change.previousRevision = static_cast<quint64>(
		qMax<qint64>(0, object.value(QStringLiteral("previousRevision")).toInteger(0)));
	change.revision = static_cast<quint64>(
		qMax<qint64>(0, object.value(QStringLiteral("revision")).toInteger(0)));

	const auto readList = [&object, &fail](const QString& name, QStringList* target) {
		const QJsonValue value = object.value(name);
		if (value.isUndefined()) {
			return true;
		}
		if (!value.isArray()) {
			fail(QStringLiteral("Поле каталога %1 должно быть массивом.").arg(name));
			return false;
		}
		for (const auto& entry : value.toArray()) {
			const QString text = entry.toString();
			if (!text.isEmpty()) {
				target->append(text);
			}
		}
		return true;
	};

	if (!readList(QStringLiteral("added"), &change.added)
		|| !readList(QStringLiteral("removed"), &change.removed)
		|| !readList(QStringLiteral("updated"), &change.updated)) {
		return std::nullopt;
	}
	return change;
}

quint64 ServiceCatalog::revision() const {
	return catalogRevision;
}

QVector<ServiceDescriptor> ServiceCatalog::services() const {
	QVector<ServiceDescriptor> result;
	result.reserve(entries.size());
	for (const auto& descriptor : entries) {
		result.append(descriptor);
	}
	return result;
}

std::optional<ServiceDescriptor> ServiceCatalog::service(const QString& id) const {
	const auto it = entries.constFind(id);
	if (it == entries.constEnd()) {
		return std::nullopt;
	}
	return *it;
}

bool ServiceCatalog::addOrUpdate(const ServiceDescriptor& descriptor,
	ServiceCatalogChange* change, QString* error) {
	if (!descriptor.validate(error)) {
		return false;
	}

	const auto existing = entries.constFind(descriptor.id);
	if (existing != entries.constEnd() && existing->toJson() == descriptor.toJson()) {
		fillEmptyChange(change, catalogRevision);
		return false;
	}

	if (change) {
		*change = ServiceCatalogChange{};
		change->previousRevision = catalogRevision;
		change->revision = catalogRevision + 1;
		if (existing == entries.constEnd()) {
			change->added.append(descriptor.id);
		}
		else {
			change->updated.append(descriptor.id);
		}
	}

	entries.insert(descriptor.id, descriptor);
	catalogRevision++;
	return true;
}

bool ServiceCatalog::remove(const QString& id, ServiceCatalogChange* change) {
	const auto it = entries.find(id);
	if (it == entries.end()) {
		fillEmptyChange(change, catalogRevision);
		return false;
	}

	if (change) {
		*change = ServiceCatalogChange{};
		change->previousRevision = catalogRevision;
		change->revision = catalogRevision + 1;
		change->removed.append(id);
	}

	entries.erase(it);
	catalogRevision++;
	return true;
}

void ServiceCatalog::replaceFrom(const ServiceCatalog& incoming) {
	entries = incoming.entries;
	catalogRevision = incoming.catalogRevision;
}

void ServiceCatalog::clear() {
	entries.clear();
	catalogRevision = 0;
}

void ServiceCatalog::setRevision(quint64 revision) {
	catalogRevision = revision;
}

QJsonObject ServiceCatalog::toJson() const {
	QJsonObject object;
	object.insert(QStringLiteral("revision"), QJsonValue(static_cast<qint64>(catalogRevision)));
	QJsonArray servicesArray;
	for (const auto& descriptor : entries) {
		servicesArray.append(descriptor.toJson());
	}
	object.insert(QStringLiteral("services"), servicesArray);
	return object;
}

std::optional<ServiceCatalog> ServiceCatalog::fromJson(const QJsonObject& object,
	QString* error) {
	auto fail = [error](const QString& message) {
		if (error) {
			*error = message;
		}
	};

	const QJsonValue revisionValue = object.value(QStringLiteral("revision"));
	if (!revisionValue.isUndefined() && !revisionValue.isDouble()) {
		fail(QStringLiteral("Ревизия каталога должна быть числом."));
		return std::nullopt;
	}
	const qint64 revision = revisionValue.toInteger(0);
	if (revision < 0) {
		fail(QStringLiteral("Ревизия каталога не может быть отрицательной."));
		return std::nullopt;
	}

	const QJsonValue servicesValue = object.value(QStringLiteral("services"));
	if (!servicesValue.isArray()) {
		fail(QStringLiteral("В каталоге нет массива сервисов."));
		return std::nullopt;
	}

	ServiceCatalog catalog;
	catalog.catalogRevision = static_cast<quint64>(revision);
	for (const auto& entry : servicesValue.toArray()) {
		if (!entry.isObject()) {
			fail(QStringLiteral("Сервис каталога должен быть объектом."));
			return std::nullopt;
		}
		const auto descriptor = ServiceDescriptor::fromJson(entry.toObject(), error);
		if (!descriptor) {
			return std::nullopt;
		}
		if (catalog.entries.contains(descriptor->id)) {
			fail(QStringLiteral("В каталоге повторяется сервис: %1.").arg(descriptor->id));
			return std::nullopt;
		}
		catalog.entries.insert(descriptor->id, *descriptor);
	}
	return catalog;
}
