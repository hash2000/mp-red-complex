#include "Libs/Resources/db/sqlite/sqlite_schema_reader.h"

#include <utility>

namespace {
QString canonicalTypeName(SQLiteColumnType type) {
	switch (type) {
	case SQLiteColumnType::Integer:
		return QStringLiteral("INTEGER");
	case SQLiteColumnType::Real:
		return QStringLiteral("REAL");
	case SQLiteColumnType::Text:
		return QStringLiteral("TEXT");
	case SQLiteColumnType::Blob:
		return QStringLiteral("BLOB");
	case SQLiteColumnType::Null:
		return QStringLiteral("NULL");
	case SQLiteColumnType::Unknown:
	default:
		return QStringLiteral("ANY");
	}
}
} // namespace

SQLiteSchemaReader::SQLiteSchemaReader(QList<SQLiteColumn> columns)
	: _columns(std::move(columns)) {
}

SQLiteSchemaReader::~SQLiteSchemaReader() = default;

int SQLiteSchemaReader::columnCount() const {
	return static_cast<int>(_columns.size());
}

bool SQLiteSchemaReader::isEmpty() const {
	return _columns.isEmpty();
}

QString SQLiteSchemaReader::columnName(int index) const {
	return column(index).name;
}

QString SQLiteSchemaReader::columnDeclaredType(int index) const {
	return column(index).declaredType;
}

QString SQLiteSchemaReader::columnTypeName(int index) const {
	const auto info = column(index);
	if (!info.declaredType.isEmpty()) {
		return info.declaredType;
	}

	return canonicalTypeName(info.type);
}

SQLiteColumnType SQLiteSchemaReader::columnType(int index) const {
	return column(index).type;
}

SQLiteColumn SQLiteSchemaReader::column(int index) const {
	if (index < 0 || index >= _columns.size()) {
		return {};
	}

	return _columns.at(index);
}

const QList<SQLiteColumn>& SQLiteSchemaReader::columns() const {
	return _columns;
}
