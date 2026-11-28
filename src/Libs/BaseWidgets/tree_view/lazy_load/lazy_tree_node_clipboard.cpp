#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_node_clipboard.h"
#include "Libs/BaseWidgets/properties/property_mime.h"

#include <QClipboard>
#include <QColor>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMimeData>
#include <QSet>

namespace {

/// Ключи JSON узла.
const char* kRootKey = "item";
const char* kIdKey = "id";
const char* kNameKey = "name";
const char* kPropertiesKey = "properties";
const char* kValueKey = "value";
const char* kMimeTypesKey = "mime-types";
/// Прежнее имя того же поля (встречается в сохранённых данных).
const char* kMimeKey = "mime";

/// Строки без пустых значений и повторов, в исходном порядке.
QStringList normalizedMimeTypes(const QStringList& mimeTypes,
	const QStringList& extra = QStringList()) {
	QStringList result;
	QSet<QString> seen;

	const auto append = [&result, &seen](const QString& raw) {
		const auto trimmed = raw.trimmed();
		if (trimmed.isEmpty()) {
			return;
		}

		const auto key = trimmed.toLower();
		if (seen.contains(key)) {
			return;
		}

		seen.insert(key);
		result.append(trimmed);
	};

	for (const auto& mimeType : mimeTypes) {
		append(mimeType);
	}
	for (const auto& mimeType : extra) {
		append(mimeType);
	}

	return result;
}

/// Идентификатор узла из JSON. Целые числа восстанавливаются как qint64 —
/// так их отдают поставщики на SQLite, поэтому узел-источник находится.
QVariant idFromJson(const QJsonValue& value) {
	if (value.isString()) {
		const auto text = value.toString().trimmed();
		return text.isEmpty() ? QVariant() : QVariant(text);
	}

	if (value.isDouble()) {
		const auto number = value.toDouble();
		const auto integral = static_cast<qint64>(number);
		return static_cast<double>(integral) == number
			? QVariant::fromValue(integral)
			: QVariant(number);
	}

	return {};
}

/// Mime-типы свойства из записи JSON: массив строк, строка или их отсутствие.
QStringList mimeTypesFromJson(const QJsonValue& value) {
	QStringList result;

	if (value.isArray()) {
		for (const auto& item : value.toArray()) {
			if (item.isString()) {
				result.append(item.toString());
			}
		}
	}
	else if (value.isString()) {
		result.append(value.toString());
	}

	return normalizedMimeTypes(result);
}

QJsonArray mimeTypesToJson(const QStringList& mimeTypes) {
	QJsonArray result;
	for (const auto& mimeType : mimeTypes) {
		result.append(mimeType);
	}

	return result;
}

} // namespace

namespace LazyTreeNodeClipboard {

QString mimeType() {
	return QStringLiteral("application/x-mp-lazy-tree-node+json");
}

bool Item::isEmpty() const {
	return !id.isValid() && name.trimmed().isEmpty() && properties.isEmpty();
}

QStringList inferredMimeTypes(const QVariant& value) {
	if (!value.isValid()) {
		return {};
	}

	switch (value.metaType().id()) {
	case QMetaType::Bool:
		return { QString::fromLatin1(PropertyMimeType::kBoolean) };
	case QMetaType::Int:
	case QMetaType::LongLong:
	case QMetaType::UInt:
	case QMetaType::ULongLong:
		return { QString::fromLatin1(PropertyMimeType::kInteger) };
	case QMetaType::Double:
	case QMetaType::Float:
		return { QString::fromLatin1(PropertyMimeType::kNumber) };
	case QMetaType::QColor:
		return { QString::fromLatin1(PropertyMimeType::kColor) };
	case QMetaType::QVariantMap:
	case QMetaType::QVariantList:
	case QMetaType::QJsonDocument:
	case QMetaType::QJsonObject:
	case QMetaType::QJsonArray:
		return { QString::fromLatin1(PropertyMimeType::kJson) };
	default:
		break;
	}

	return { QString::fromLatin1(PropertyMimeType::kText) };
}

QJsonValue valueToJson(const QVariant& value) {
	if (!value.isValid() || value.isNull()) {
		return QJsonValue();
	}

	const auto type = value.metaType().id();

	// Цвет не сериализуется QJsonValue напрямую: храним его строкой.
	if (type == QMetaType::QColor) {
		const auto color = value.value<QColor>();
		return color.isValid() ? QJsonValue(color.name(QColor::HexArgb)) : QJsonValue();
	}

	if (type == QMetaType::QJsonDocument) {
		const auto document = value.toJsonDocument();
		if (document.isObject()) {
			return document.object();
		}
		if (document.isArray()) {
			return document.array();
		}

		return QJsonValue();
	}

	if (type == QMetaType::QByteArray) {
		return QJsonValue(QString::fromUtf8(value.toByteArray()));
	}

	const auto json = QJsonValue::fromVariant(value);
	return json.isUndefined() ? QJsonValue(value.toString()) : json;
}

QVariant valueFromJson(const QJsonValue& value, const QStringList& mimeTypes) {
	if (value.isNull() || value.isUndefined()) {
		return {};
	}

	const auto primary = PropertyMime::primaryMimeType(mimeTypes);
	switch (PropertyMime::editorType(primary)) {
	case PropertyType::Boolean:
		return value.toBool();
	case PropertyType::Number:
		return PropertyMime::isInteger(primary)
			? QVariant(value.toVariant().toLongLong())
			: QVariant(value.toVariant().toDouble());
	case PropertyType::Color: {
		const QColor color(value.toString());
		return color.isValid() ? QVariant(color) : QVariant(value.toString());
	}
	default:
		break;
	}

	if (value.isObject()) {
		return value.toObject().toVariantMap();
	}
	if (value.isArray()) {
		return value.toArray().toVariantList();
	}

	return value.toVariant();
}

QJsonObject toJson(const Item& item) {
	QJsonObject node;

	if (item.id.isValid() && !item.id.isNull()) {
		node.insert(QString::fromLatin1(kIdKey), valueToJson(item.id));
	}

	if (!item.name.isEmpty()) {
		node.insert(QString::fromLatin1(kNameKey), item.name);
	}

	QJsonObject properties;
	for (auto it = item.properties.cbegin(); it != item.properties.cend(); it++) {
		const auto& property = it.value();
		QJsonObject entry;

		entry.insert(QString::fromLatin1(kValueKey), valueToJson(property.value));

		if (!property.mimeTypes.isEmpty()) {
			entry.insert(QString::fromLatin1(kMimeTypesKey), mimeTypesToJson(property.mimeTypes));
		}

		properties.insert(it.key(), entry);
	}

	if (!properties.isEmpty()) {
		node.insert(QString::fromLatin1(kPropertiesKey), properties);
	}

	QJsonObject root;
	root.insert(QString::fromLatin1(kRootKey), node);
	return root;
}

bool fromJsonObject(const QJsonObject& root, Item* item, QString* error) {
	const auto fail = [error](const QString& message) {
		if (error) {
			*error = message;
		}

		return false;
	};

	if (!item) {
		return fail(QStringLiteral("Не задан приёмник JSON узла"));
	}

	*item = Item();

	// Допускаем и обёртку {"item": {...}}, и сам объект узла.
	const auto node = root.value(QString::fromLatin1(kRootKey)).isObject()
		? root.value(QString::fromLatin1(kRootKey)).toObject()
		: root;

	if (node.isEmpty()) {
		return fail(QStringLiteral("JSON узла пуст"));
	}

	item->id = idFromJson(node.value(QString::fromLatin1(kIdKey)));
	item->name = node.value(QString::fromLatin1(kNameKey)).toString().trimmed();

	const auto properties = node.value(QString::fromLatin1(kPropertiesKey)).toObject();
	for (auto it = properties.constBegin(); it != properties.constEnd(); it++) {
		if (it.key().trimmed().isEmpty()) {
			continue;
		}

		Property property;
		const auto entry = it.value();

		// Краткая форма: значение свойства записано прямо в JSON.
		if (!entry.isObject()) {
			property.value = valueFromJson(entry, {});
			item->properties.insert(it.key(), property);
			continue;
		}

		const auto entryObject = entry.toObject();
		const bool structured = entryObject.contains(QString::fromLatin1(kValueKey))

			|| entryObject.contains(QString::fromLatin1(kMimeTypesKey))
			|| entryObject.contains(QString::fromLatin1(kMimeKey));
		if (!structured) {
			property.value = valueFromJson(entry, {});
			item->properties.insert(it.key(), property);
			continue;
		}

		property.mimeTypes = mimeTypesFromJson(entryObject.contains(QString::fromLatin1(kMimeTypesKey))
			? entryObject.value(QString::fromLatin1(kMimeTypesKey))
			: entryObject.value(QString::fromLatin1(kMimeKey)));

		if (entryObject.contains(QString::fromLatin1(kValueKey))) {
			property.value = valueFromJson(entryObject.value(QString::fromLatin1(kValueKey)),
				property.mimeTypes);
		}

		item->properties.insert(it.key(), property);
	}

	if (item->isEmpty()) {
		return fail(QStringLiteral("В JSON нет ни идентификатора, ни имени, ни свойств узла"));
	}

	return true;
}

bool fromJson(const QByteArray& json, Item* item, QString* error) {
	if (json.trimmed().isEmpty()) {
		if (error) {
			*error = QStringLiteral("Буфер обмена пуст");
		}
		return false;
	}

	QJsonParseError parseError;
	const auto document = QJsonDocument::fromJson(json, &parseError);
	if (parseError.error != QJsonParseError::NoError) {
		if (error) {
			*error = QStringLiteral("Некорректный JSON узла: %1").arg(parseError.errorString());
		}
		return false;
	}

	if (!document.isObject()) {
		if (error) {
			*error = QStringLiteral("Ожидался JSON-объект узла");
		}
		return false;
	}

	return fromJsonObject(document.object(), item, error);
}

bool copyToClipboard(const Item& item) {
	auto* clipboard = QGuiApplication::clipboard();
	if (!clipboard) {
		return false;
	}

	const auto json = QJsonDocument(toJson(item)).toJson(QJsonDocument::Indented);

	auto* mimeData = new QMimeData;
	mimeData->setData(mimeType(), json);
	// Текст нужен, чтобы JSON можно было посмотреть и поправить вручную.
	mimeData->setText(QString::fromUtf8(json));
	clipboard->setMimeData(mimeData);
	return true;
}

bool pasteFromClipboard(Item* item, QString* error) {
	auto* clipboard = QGuiApplication::clipboard();
	if (!clipboard) {
		if (error) {
			*error = QStringLiteral("Буфер обмена недоступен");
		}
		return false;
	}

	if (const auto* mimeData = clipboard->mimeData()) {
		if (mimeData->hasFormat(mimeType())) {
			return fromJson(mimeData->data(mimeType()), item, error);
		}
	}

	const auto text = clipboard->text().trimmed();
	if (text.isEmpty()) {
		if (error) {
			*error = QStringLiteral("В буфере обмена нет узла");
		}
		return false;
	}

	return fromJson(text.toUtf8(), item, error);
}

} // namespace LazyTreeNodeClipboard
