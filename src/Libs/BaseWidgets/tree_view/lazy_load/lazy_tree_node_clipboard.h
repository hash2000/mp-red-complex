#pragma once
#include <QByteArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVariant>

/// JSON узла дерева для буфера обмена.
///
/// Формат:
/// {
///   "item": {
///     "id": "идентификатор узла",
///     "name": "новое имя узла",
///     "properties": {
///       "property_name": {
///         "value": "значение",
///         "mime-types": [ "text/plain" ]
///       }
///     }
///   }
/// }
///
/// Поле `id` необязательно: вставка узла с идентификатором дублирует запись
/// базы со всеми её параметрами, а узел без идентификатора создаётся по
/// данным JSON. Поле `properties` заполняется только тем, что нужно добавить
/// или перекрыть: параметры, которых нет в базе. Значения свойств хранятся
/// прямо в JSON.
namespace LazyTreeNodeClipboard {

/// Mime-тип буфера обмена с JSON узла.
QString mimeType();

/// Свойство узла в JSON.
struct Property {
	QVariant value;       ///< значение свойства
	QStringList mimeTypes; ///< mime-типы значения
};

/// Узел в JSON. Ключи свойств упорядочены по имени.
struct Item {
	QVariant id;
	QString name;
	QMap<QString, Property> properties;

	/// Пустой элемент: нет ни идентификатора, ни имени.
	bool isEmpty() const;
};

/// Mime-типы значения по типу QVariant — когда явные mime-типы не заданы.
QStringList inferredMimeTypes(const QVariant& value);

/// Значение QVariant в JSON-значение. QColor хранится строкой #aarrggbb,
/// структуры (QVariantMap/QVariantList/QJsonDocument) — объектом/массивом.
QJsonValue valueToJson(const QVariant& value);

/// Обратное преобразование: значение JSON по mime-типам свойства.
/// Объекты и массивы дают QVariantMap/QVariantList; bool, целые, дробные и
/// цвета восстанавливаются по mime-типам.
QVariant valueFromJson(const QJsonValue& value, const QStringList& mimeTypes);

QJsonObject toJson(const Item& item);
bool fromJsonObject(const QJsonObject& root, Item* item, QString* error = nullptr);
bool fromJson(const QByteArray& json, Item* item, QString* error = nullptr);

/// Записать JSON в буфер обмена (текстом и отдельным mime-типом).
bool copyToClipboard(const Item& item);

/// Прочитать JSON из буфера обмена: сначала mime-тип узла, затем текст.
/// false — в буфере обмена нет JSON узла (error описывает причину).
bool pasteFromClipboard(Item* item, QString* error = nullptr);

} // namespace LazyTreeNodeClipboard
