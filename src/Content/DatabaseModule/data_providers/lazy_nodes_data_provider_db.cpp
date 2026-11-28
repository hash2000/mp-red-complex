#include "Content/DatabaseModule/data_providers/lazy_nodes_data_provider_db.h"
#include "Libs/BaseWidgets/properties/property_mime.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_builder.h"
#include "Libs/BaseWidgets/tree_view/lazy_load/lazy_tree_data_node.h"

#include "Content/DatabaseModule/services/databases_service.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/Resources/db/sqlite/sqlite_reader.h"

#include <QColor>
#include <QDebug>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>

namespace {

/// Выборка уровня дерева: непосредственные дети запрошенного узла и, сразу,
/// вложенные узлы веток с признаком «узел всегда открыт».
///
/// Рекурсивная часть спускается от загруженного узла p к его детям c, пока у p
/// выставлено expanded: если проверять expanded у самого ребёнка (c.expanded),
/// то у раскрытого узла пропали бы нераскрытые дети, поэтому условие стоит на
/// родителе. UNION (без ALL) отсекает повторы — повреждённые данные с циклом в
/// parent_id не приводят к бесконечной рекурсии. Ветка без признака остаётся
/// ленивой: узел приходит с пустым списком детей и грузит их при раскрытии.
const QString kSqlSelectTemplate = R"(
	with recursive
	loaded as (
		select
			t.id,
			t.parent_id,
			t.name,
			t.expanded,
			case
				when exists (
					select 1
					from {{table}} as child
					where child.parent_id = t.id
				)
				then 1
				else 0
			end as has_children
		from {{table}} as t
		where {{scope}}
		union
		-- Вложенные узлы раскрытой ветки.
		select
			c.id,
			c.parent_id,
			c.name,
			c.expanded,
			case
				when exists (
					select 1
					from {{table}} as child
					where child.parent_id = c.id
				)
				then 1
				else 0
			end as has_children
		from {{table}} as c
		join loaded as p on c.parent_id = p.id and p.expanded = 1
	)
	select
		loaded.id,
		loaded.parent_id,
		loaded.name,
		loaded.has_children,
		loaded.expanded
	from loaded
	order by loaded.name collate nocase, loaded.id
)";

const QString kSqlSelectByIdTemplate = R"(
	select
		t.id,
		t.parent_id,
		t.name,
		t.expanded,
		case
			when exists (
				select 1
				from {{table}} as child
				where child.parent_id = t.id
			)
			then 1
			else 0
		end as has_children
	from {{table}} as t
	where t.id = :id
)";

const QString kSqlDeleteTemplate = R"(
	delete from {{table}} where id = :id
)";

/// Обновление узла. Признак expanded здесь не меняется: update() вызывается и
/// для узлов из результатов поиска, где раскрытие вычислено запросом и не
/// должно попадать в базу. Признак сохраняет kSqlUpdateExpandedTemplate.
const QString kSqlUpdateTemplate = R"(
	update {{table}} set
		parent_id = :parent_id,
		name = :name
	where id = :id
)";

const QString kSqlUpdateExpandedTemplate = R"(
	update {{table}} set expanded = :expanded where id = :id
)";

const QString kSqlInsertTemplate = R"(
	insert into {{table}} (parent_id, name, expanded)
	values (:parent_id, :name, :expanded)
)";

const QString kSqlSearchTemplate = R"(
	with recursive
	found as (
		select
			qt.id as id,
			qt.parent_id,
			qt.name,
			case
				when exists (
					select 1
					from {{table}} as child
					where child.parent_id = qt.id
				)
				then 1
				else 0
			end as has_children
		from {{table}} as qt
		where qt.name like '%' || :search_text || '%'
	),
	raw as (
		-- Найденные узлы изначально считаются закрытыми.
		select
			id,
			parent_id,
			name,
			has_children,
			0 as expanded
		from found
		union all
		-- Предки найденных узлов должны быть раскрыты.
		select
			p.id,
			p.parent_id,
			p.name,
			1 as has_children,
			1 as expanded
		from {{table}} as p
		join raw as c on c.parent_id = p.id
	),
	cte as (
		select
			id,
			parent_id,
			name,
			max(has_children) as has_children,
			max(expanded) as expanded
		from raw
		group by
			id,
			parent_id,
			name
	)
	select
		q.id,
		q.parent_id,
		q.name,
		cte.has_children,
		cte.expanded
	from cte
	join {{table}} as q on q.id = cte.id
	order by q.name collate nocase, q.id
)";

/// Свойства узла: значение каждой строки — одна запись.
const QString kSqlDeletePropertiesTemplate = R"(
	delete from {{properties_table}} where source_id = :source_id
)";

const QString kSqlInsertPropertyTemplate = R"(
	insert into {{properties_table}} (source_id, name, value)
	values (:source_id, :name, :value)
)";

const QString kSqlInsertPropertyMimeTemplate = R"(
	insert into {{mime_types_table}} (source_id, property_name, name)
	values (:source_id, :property_name, :name)
)";

/// Свойства пачки загруженных узлов. Порядок вставки строк (rowid) сохраняет
/// порядок mime-типов: первый mime-тип задаёт редактор значения.
const QString kSqlSelectPropertiesTemplate = R"(
	select source_id, name, value
	from {{properties_table}}
	where source_id in ({{ids}})
	order by rowid
)";

const QString kSqlSelectPropertyMimeTypesTemplate = R"(
	select source_id, property_name, name
	from {{mime_types_table}}
	where source_id in ({{ids}})
	order by rowid
)";

/// Сколько узлов грузится одним запросом свойств: SQLite ограничивает число
/// параметров одного запроса (по умолчанию 999), поэтому список режется.
constexpr int kNodesPerPropertiesQuery = 400;

QString quoteIdentifier(const QString& identifier) {
	QString quoted = identifier;
	quoted.replace('"', "\"\"");
	return QStringLiteral("\"%1\"").arg(quoted);
}

/// Текстовое представление значения свойства для `nodes_properties.value`.
QString propertyValueToText(const QVariant& value) {
	if (!value.isValid() || value.isNull()) {
		return {};
	}

	const auto type = value.metaType().id();
	if (type == QMetaType::QVariantMap || type == QMetaType::QVariantList) {
		return QString::fromUtf8(
			QJsonDocument::fromVariant(value).toJson(QJsonDocument::Compact));
	}
	if (type == QMetaType::QColor) {
		return value.value<QColor>().name(QColor::HexArgb);
	}
	if (type == QMetaType::QByteArray) {
		return QString::fromUtf8(value.toByteArray());
	}
	if (type == QMetaType::Bool) {
		return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
	}
	if (type == QMetaType::Int || type == QMetaType::LongLong
		|| type == QMetaType::UInt || type == QMetaType::ULongLong) {
		return QString::number(value.toLongLong());
	}
	if (type == QMetaType::Double || type == QMetaType::Float) {
		return QString::number(value.toDouble(), 'g', 15);
	}

	return value.toString();
}

/// Восстанавливает значение свойства из текста `nodes_properties.value` по
/// mime-типам: boolean, числа и цвета разбираются по типу, JSON — в структуру,
/// остальное остаётся текстом.
QVariant propertyValueFromText(const QString& text, const QStringList& mimeTypes) {
	const auto primary = PropertyMime::primaryMimeType(mimeTypes);
	switch (PropertyMime::editorType(primary)) {
	case PropertyType::Boolean:
		return text.trimmed().compare(QStringLiteral("true"), Qt::CaseInsensitive) == 0;
	case PropertyType::Number:
		if (PropertyMime::isInteger(primary)) {
			bool ok = false;
			const auto number = text.toLongLong(&ok);
			return ok ? QVariant(number) : QVariant(0);
		}

		{
			bool ok = false;
			const auto number = text.toDouble(&ok);
			return ok ? QVariant(number) : QVariant(0.0);
		}
	case PropertyType::Color: {
		const QColor color(text);
		if (color.isValid()) {
			return color;
		}

		return text;
	}
	default:
		break;
	}

	if (primary.trimmed().compare(QLatin1String(PropertyMimeType::kJson),
		Qt::CaseInsensitive) == 0) {
		QJsonParseError error;
		const auto document = QJsonDocument::fromJson(text.toUtf8(), &error);
		if (error.error == QJsonParseError::NoError && !document.isNull()) {
			return document.isArray() ? QVariant(document.array().toVariantList())
				: QVariant(document.object().toVariantMap());
		}
	}

	return text;
}

} // namespace

class LazyNodesDataProviderDb::Private {
public:
	Private(LazyNodesDataProviderDb* parent, DatabasesService* databasesService,
		const QString& databaseName, const QString& tableName)
		: q(parent)
		, databasesService(databasesService)
		, databaseName(databaseName)
		, tableName(tableName)
		, propertiesTable(tableName + QStringLiteral("_properties"))
		, mimeTypesTable(tableName + QStringLiteral("_properties_mime_types")) {

		const QString quotedTable = quoteIdentifier(tableName);
		const QString quotedProperties = quoteIdentifier(propertiesTable);
		const QString quotedMimeTypes = quoteIdentifier(mimeTypesTable);

		const auto build = [&](const QString& sql, const QString& scope = {}) {
			QString result = sql;
			result.replace("{{table}}", quotedTable);
			result.replace("{{properties_table}}", quotedProperties);
			result.replace("{{mime_types_table}}", quotedMimeTypes);
			result.replace("{{scope}}", scope);
			return result;
		};

		sqlSelectRoots = build(kSqlSelectTemplate, QStringLiteral("t.parent_id is null"));
		sqlSelectChildren = build(kSqlSelectTemplate,
			QStringLiteral("t.parent_id = :parent_id"));
		sqlSelectById = build(kSqlSelectByIdTemplate);
		sqlInsert = build(kSqlInsertTemplate);
		sqlDelete = build(kSqlDeleteTemplate);
		sqlUpdate = build(kSqlUpdateTemplate);
		sqlUpdateExpanded = build(kSqlUpdateExpandedTemplate);
		sqlSearch = build(kSqlSearchTemplate);
		sqlDeleteProperties = build(kSqlDeletePropertiesTemplate);
		sqlInsertProperty = build(kSqlInsertPropertyTemplate);
		sqlInsertPropertyMime = build(kSqlInsertPropertyMimeTemplate);
		sqlSelectProperties = build(kSqlSelectPropertiesTemplate);
		sqlSelectPropertyMimeTypes = build(kSqlSelectPropertyMimeTypesTemplate);
	}

	LazyNodesDataProviderDb* q;
	DatabasesService* databasesService;
	QString databaseName;
	QString tableName;
	/// Таблица свойств узлов: `<table>_properties`.
	QString propertiesTable;
	/// Таблица mime-типов свойств: `<table>_properties_mime_types`.
	QString mimeTypesTable;


	QString sqlSelectRoots;
	QString sqlSelectChildren;
	QString sqlSelectById;
	QString sqlInsert;
	QString sqlDelete;
	QString sqlUpdate;
	QString sqlUpdateExpanded;
	QString sqlSearch;
	QString sqlDeleteProperties;
	QString sqlInsertProperty;
	QString sqlInsertPropertyMime;
	QString sqlSelectProperties;
	QString sqlSelectPropertyMimeTypes;

	mutable QString lastError;

	SQLiteConnection* connection() const;
	LazyTreeNodeList readNodes(const std::unique_ptr<SQLiteReader>& reader) const;

	/// Загрузить свойства узлов: значения и mime-типы из таблиц свойств.
	void loadProperties(const LazyTreeNodeList& nodes) const;
	bool loadPropertiesChunk(SQLiteConnection* connection,
		const LazyTreeNodeList& chunk) const;

	/// Заменить свойства узла в таблицах свойств (вызывается в транзакции).
	bool saveProperties(SQLiteConnection* connection, const LazyTreeNodePtr& node);

};

SQLiteConnection* LazyNodesDataProviderDb::Private::connection() const {
	lastError.clear();

	if (!databasesService) {
		lastError = QStringLiteral("Сервис баз данных не задан");
		return nullptr;
	}

	auto* result = databasesService->connection(databaseName);
	if (!result) {
		lastError = QStringLiteral("Не удалось открыть хранилище «%1»").arg(databaseName);
		qWarning() << "LazyNodesDataProviderDb:" << lastError;
	}

	return result;
}

LazyTreeNodeList LazyNodesDataProviderDb::Private::readNodes(
	const std::unique_ptr<SQLiteReader>& reader) const {
	LazyTreeNodeList result;

	if (!reader) {
		return result;
	}

	while (reader->next()) {
		const auto node = q->createTreeNode();
		if (!node) {
			continue;
		}

		node->setId(reader->value("id"));
		node->setName(reader->value("name").toString());
		node->setExpanded(reader->value("expanded").toInt() != 0);

		const auto parentId = reader->value("parent_id");
		if (!parentId.isNull()) {
			node->setParentId(parentId);
		}

		if (reader->value("has_children").toLongLong() > 0) {
			// Дети есть, но по умолчанию их нужно загружать отдельным
			// запросом. Узлы, пришедшие в составе раскрытой ветки, получат
			// готовый список детей при сборке дерева в get().
			node->setChildren(LazyTreeNodeList());
		}

		result.push_back(node);
	}

	return result;
}

void LazyNodesDataProviderDb::Private::loadProperties(const LazyTreeNodeList& nodes) const {
	if (nodes.empty()) {
		return;
	}

	auto* database = connection();
	if (!database) {
		return;
	}

	// Число параметров одного запроса ограничено, поэтому узлы читаются
	// пачками по kNodesPerPropertiesQuery.
	for (size_t offset = 0; offset < nodes.size(); offset += kNodesPerPropertiesQuery) {
		LazyTreeNodeList chunk;
		for (size_t index = offset;
			index < nodes.size() && index < offset + kNodesPerPropertiesQuery; index++) {
			chunk.push_back(nodes[index]);
		}

		if (!loadPropertiesChunk(database, chunk)) {
			return;
		}
	}
}

bool LazyNodesDataProviderDb::Private::loadPropertiesChunk(SQLiteConnection* connection,
	const LazyTreeNodeList& chunk) const {
	QStringList placeholders;
	QHash<QString, LazyTreeNodePtr> byId;
	QVariantList ids;

	for (int index = 0; index < static_cast<int>(chunk.size()); index++) {
		const auto& node = chunk[index];
		if (!node) {
			continue;
		}

		placeholders << QStringLiteral(":id%1").arg(index);
		ids << node->id();
		byId.insert(node->id().toString(), node);
	}

	if (placeholders.isEmpty()) {
		return true;
	}

	const auto idList = placeholders.join(QStringLiteral(", "));

	// Сначала mime-типы: от них зависит, хранится ли значение в блоке.
	QHash<QString, QHash<QString, QStringList>> mimeTypes;
	{
		auto sql = sqlSelectPropertyMimeTypes;
		sql.replace(QStringLiteral("{{ids}}"), idList);

		auto reader = connection->prepare(sql);
		if (!reader) {
			lastError = connection->lastError();
			return false;
		}

		for (int index = 0; index < static_cast<int>(chunk.size()); index++) {
			if (chunk[index]) {
				reader->bindValue(QStringLiteral(":id%1").arg(index), chunk[index]->id());
			}
		}

		while (reader->next()) {
			const auto nodeId = reader->value(QStringLiteral("source_id")).toString();
			const auto property = reader->value(QStringLiteral("property_name")).toString();
			const auto mimeType = reader->value(QStringLiteral("name")).toString();
			if (nodeId.isEmpty() || property.isEmpty() || mimeType.isEmpty()) {
				continue;
			}

			mimeTypes[nodeId][property].append(mimeType);
		}
	}

	for (auto nodeIt = mimeTypes.cbegin(); nodeIt != mimeTypes.cend(); nodeIt++) {
		const auto node = byId.value(nodeIt.key());
		if (!node) {
			continue;
		}

		const auto& properties = nodeIt.value();
		for (auto it = properties.cbegin(); it != properties.cend(); it++) {
			node->setPropertyMimeTypes(it.key(), it.value());
		}
	}

	auto sql = sqlSelectProperties;
	sql.replace(QStringLiteral("{{ids}}"), idList);

	auto reader = connection->prepare(sql);
	if (!reader) {
		lastError = connection->lastError();
		return false;
	}

	for (int index = 0; index < static_cast<int>(chunk.size()); index++) {
		if (chunk[index]) {
			reader->bindValue(QStringLiteral(":id%1").arg(index), chunk[index]->id());
		}
	}

	while (reader->next()) {
		const auto node = byId.value(reader->value(QStringLiteral("source_id")).toString());
		if (!node) {
			continue;
		}

		const auto name = reader->value(QStringLiteral("name")).toString();
		if (name.isEmpty()) {
			continue;
		}

		const auto stored = reader->value(QStringLiteral("value"));
		if (!stored.isValid() || stored.isNull()) {
			node->setProperty(name, QVariant());
			continue;
		}

		const auto text = stored.toString();
		const auto mimeList = node->propertyMimeTypes(name);

		node->setProperty(name, propertyValueFromText(text, mimeList));
	}

	return true;
}

bool LazyNodesDataProviderDb::Private::saveProperties(SQLiteConnection* connection,
	const LazyTreeNodePtr& node) {
	if (!connection || !node) {
		return false;
	}

	lastError.clear();

	// Свойства узла заменяются целиком: прежние строки удаляются, mime-типы
	// уходят каскадом. Поэтому update() одинаково работает и для новых
	// параметров, и для удалённых.
	auto remove = connection->prepare(sqlDeleteProperties);
	if (!remove) {
		lastError = connection->lastError();
		return false;
	}

	remove->bindValue(QStringLiteral(":source_id"), node->id());
	if (!remove->exec()) {
		lastError = connection->lastError();
		qWarning() << "LazyNodesDataProviderDb: delete properties failed for id"
			<< node->id() << lastError;
		return false;
	}

	const auto properties = node->properties();
	if (properties.isEmpty()) {
		return true;
	}

	auto insertProperty = connection->prepare(sqlInsertProperty);
	auto insertMime = connection->prepare(sqlInsertPropertyMime);
	if (!insertProperty || !insertMime) {
		lastError = connection->lastError();
		return false;
	}

	for (auto it = properties.cbegin(); it != properties.cend(); it++) {
		const auto name = it.key();
		QVariant stored;

		// Значение свойства хранится текстом прямо в nodes_properties.value:
		// отдельных записей-блоков нет.
		if (it.value().isValid()) {
			stored = propertyValueToText(it.value());
		}

		// Запрос переиспользуется: перед повторным биндингом его нужно
		// сбросить (после exec() параметры повторно не привязываются).
		insertProperty->reset();
		insertProperty->bindValue(QStringLiteral(":source_id"), node->id());
		insertProperty->bindValue(QStringLiteral(":name"), name);
		insertProperty->bindValue(QStringLiteral(":value"), stored);
		if (!insertProperty->exec()) {
			lastError = connection->lastError();
			qWarning() << "LazyNodesDataProviderDb: property insert failed for id"
				<< node->id() << name << lastError;
			return false;
		}

		const auto mimeTypes = node->propertyMimeTypes(name);
		for (const auto& mimeType : mimeTypes) {
			const auto mime = mimeType.trimmed();
			if (mime.isEmpty()) {
				continue;
			}

			insertMime->reset();
			insertMime->bindValue(QStringLiteral(":source_id"), node->id());
			insertMime->bindValue(QStringLiteral(":property_name"), name);
			insertMime->bindValue(QStringLiteral(":name"), mime);
			if (!insertMime->exec()) {
				lastError = connection->lastError();
				qWarning() << "LazyNodesDataProviderDb: property mime insert failed for id"
					<< node->id() << name << lastError;
				return false;
			}
		}
	}

	return true;
}

LazyNodesDataProviderDb::LazyNodesDataProviderDb(DatabasesService* databasesService,
	const QString& databaseName, const QString& tableName)
	: d(std::make_unique<Private>(this, databasesService, databaseName, tableName)) {
	static const QRegularExpression validTableName(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*$"));
	if (!validTableName.match(tableName).hasMatch()) {
		qWarning() << "LazyNodesDataProviderDb: suspicious table name" << tableName;
	}

	if (tableName.isEmpty()) {
		qWarning() << "LazyNodesDataProviderDb: table name is empty";
	}
}

LazyNodesDataProviderDb::~LazyNodesDataProviderDb() = default;

LazyTreeNodePtr LazyNodesDataProviderDb::createTreeNode() {
	return std::make_shared<LazyTreeDataNode>();
}

LazyTreeNodePtr LazyNodesDataProviderDb::createRootNode() {
	return std::make_shared<LazyTreeDataNode>();
}

LazyTreeNodeList LazyNodesDataProviderDb::get(const QVariant& parentId) const {
	auto* connection = d->connection();
	if (!connection) {
		return {};
	}

	const bool roots = !parentId.isValid() || parentId.isNull();

	std::unique_ptr<SQLiteReader> reader;
	if (roots) {
		reader = connection->executeQuery(d->sqlSelectRoots);
	}
	else {
		reader = connection->prepare(d->sqlSelectChildren);
		if (reader) {
			reader->bindValue(":parent_id", parentId);
		}
	}

	if (!reader) {
		d->lastError = connection->lastError();
		return {};
	}

	// Запрос возвращает не только детей запрошенного узла, но и вложенные
	// узлы раскрытых веток: собираем из плоского списка дерево. Узлы, чьи
	// дети не пришли, остаются ленивыми (пустой список в readNodes).
	auto nodes = d->readNodes(reader);
	d->loadProperties(nodes);
	return LazyTreeBuilder::buildFromFlat(nodes);
}

LazyTreeNodePtr LazyNodesDataProviderDb::getNode(const QVariant& id) const {
	if (!id.isValid() || id.isNull()) {
		return nullptr;
	}

	auto* connection = d->connection();
	if (!connection) {
		return nullptr;
	}

	auto reader = connection->prepare(d->sqlSelectById);
	if (!reader) {
		d->lastError = connection->lastError();
		return nullptr;
	}

	reader->bindValue(":id", id);
	auto nodes = d->readNodes(reader);
	if (nodes.empty()) {
		return nullptr;
	}

	d->loadProperties(nodes);
	return nodes.front();
}

LazyTreeNodeList LazyNodesDataProviderDb::search(const QString& text) const {
	const auto connection = d->connection();
	if (!connection) {
		return {};
	}

	auto reader = connection->prepare(d->sqlSearch);
	if (!reader) {
		d->lastError = connection->lastError();
		return {};
	}

	reader->bindValue(":search_text", text);

	auto nodes = d->readNodes(reader);
	d->loadProperties(nodes);
	return LazyTreeBuilder::buildFromFlat(nodes);
}

bool LazyNodesDataProviderDb::remove(const QVariant& id) {
	auto* connection = d->connection();
	if (!connection) {
		return false;
	}

	auto statement = connection->prepare(d->sqlDelete);
	if (!statement) {
		d->lastError = connection->lastError();
		return false;
	}

	statement->bindValue(":id", id);

	if (!statement->exec()) {
		d->lastError = connection->lastError();
		qWarning() << "LazyNodesDataProviderDb: delete failed for id" << id << d->lastError;
		return false;
	}

	return true;
}

bool LazyNodesDataProviderDb::update(const LazyTreeNodePtr& node) {
	if (!node) {
		return false;
	}

	auto* connection = d->connection();
	if (!connection) {
		return false;
	}

	// Узел и его свойства обновляются одной транзакцией: иначе при ошибке
	// свойства остались бы удалёнными без новых значений.
	const bool ownTransaction = !connection->inTransaction();
	if (ownTransaction && !connection->beginTransaction()) {
		d->lastError = connection->lastError();
		return false;
	}

	const auto fail = [this, connection, ownTransaction](const QString& error) {
		d->lastError = error;
		if (ownTransaction) {
			connection->rollback();
		}
		return false;
	};

	auto statement = connection->prepare(d->sqlUpdate);
	if (!statement) {
		return fail(connection->lastError());
	}

	statement->bindValue(":parent_id", node->parentId());
	statement->bindValue(":name", node->name());
	statement->bindValue(":id", node->id());

	if (!statement->exec()) {
		qWarning() << "LazyNodesDataProviderDb: update failed for id" << node->id()
			<< connection->lastError();
		return fail(connection->lastError());
	}

	// Свойства пишутся после узла: statement ещё держит подготовленный запрос,
	// но других обращений к нему нет.
	if (!d->saveProperties(connection, node)) {
		return fail(d->lastError);
	}

	if (ownTransaction && !connection->commit()) {
		d->lastError = connection->lastError();
		return false;
	}

	return true;
}

bool LazyNodesDataProviderDb::add(const LazyTreeNodePtr& node) {
	if (!node) {
		return false;
	}

	auto* connection = d->connection();
	if (!connection) {
		return false;
	}

	// Узел и его свойства сохраняются одной транзакцией: при ошибке в
	// свойствах узел не должен остаться без параметров.
	const bool ownTransaction = !connection->inTransaction();
	if (ownTransaction && !connection->beginTransaction()) {
		d->lastError = connection->lastError();
		return false;
	}

	const auto fail = [this, connection, ownTransaction](const QString& error) {
		d->lastError = error;
		if (ownTransaction) {
			connection->rollback();
		}
		return false;
	};

	auto statement = connection->prepare(d->sqlInsert);
	if (!statement) {
		return fail(connection->lastError());
	}

	statement->bindValue(":parent_id", node->parentId());
	statement->bindValue(":name", node->name());
	statement->bindValue(":expanded", node->expanded() ? 1 : 0);

	if (!statement->exec()) {
		qWarning() << "LazyNodesDataProviderDb: insert failed for name" << node->name()
			<< connection->lastError();
		return fail(connection->lastError());
	}

	const qint64 lastInsertId = statement->lastInsert();
	node->setId(QVariant::fromValue(lastInsertId));

	if (!d->saveProperties(connection, node)) {
		return fail(d->lastError);
	}

	if (ownTransaction && !connection->commit()) {
		d->lastError = connection->lastError();
		return false;
	}

	onNodeInserted(node, lastInsertId);

	return true;
}

bool LazyNodesDataProviderDb::setExpanded(const QVariant& id, bool expanded) {
	if (!id.isValid() || id.isNull()) {
		return false;
	}

	auto* connection = d->connection();
	if (!connection) {
		return false;
	}

	auto statement = connection->prepare(d->sqlUpdateExpanded);
	if (!statement) {
		d->lastError = connection->lastError();
		return false;
	}

	statement->bindValue(":expanded", expanded ? 1 : 0);
	statement->bindValue(":id", id);

	if (!statement->exec()) {
		d->lastError = connection->lastError();
		qWarning() << "LazyNodesDataProviderDb: expanded update failed for id" << id
			<< d->lastError;
		return false;
	}

	return true;
}

QString LazyNodesDataProviderDb::lastError() const {
	return d->lastError;
}

void LazyNodesDataProviderDb::onNodeInserted(const LazyTreeNodePtr& node, qint64 lastInsertId) {
	Q_UNUSED(node);
	Q_UNUSED(lastInsertId);
}

void LazyNodesDataProviderDb::setLastError(const QString& error) const {
	d->lastError = error;
}
