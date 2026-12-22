#include "Libs/Resources/db/sqlite/sqlite_reader.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include <QDebug>
#include <QVector>
#include <sqlite3.h>

namespace {
SQLiteColumnType typeFromSqlite(int type) {
	switch (type) {
	case SQLITE_INTEGER:
		return SQLiteColumnType::Integer;
	case SQLITE_FLOAT:
		return SQLiteColumnType::Real;
	case SQLITE_TEXT:
		return SQLiteColumnType::Text;
	case SQLITE_BLOB:
		return SQLiteColumnType::Blob;
	case SQLITE_NULL:
		return SQLiteColumnType::Null;
	default:
		return SQLiteColumnType::Unknown;
	}
}

/// Тип по объявлению столбца — правила affinity SQLite. Пустое объявление
/// (выражения) и непонятные типы уточняются по фактическим значениям.
SQLiteColumnType typeFromDeclared(const QString& declaredType) {
	const QString upper = declaredType.toUpper();
	if (upper.contains(QStringLiteral("INT"))) {
		return SQLiteColumnType::Integer;
	}
	if (upper.contains(QStringLiteral("CHAR")) || upper.contains(QStringLiteral("CLOB"))
		|| upper.contains(QStringLiteral("TEXT"))) {
		return SQLiteColumnType::Text;
	}
	if (upper.contains(QStringLiteral("BLOB"))) {
		return SQLiteColumnType::Blob;
	}
	if (upper.contains(QStringLiteral("REAL")) || upper.contains(QStringLiteral("FLOA"))
		|| upper.contains(QStringLiteral("DOUB"))) {
		return SQLiteColumnType::Real;
	}
	return SQLiteColumnType::Unknown;
}
} // namespace

class SQLiteReader::Private {
public:
	Private(SQLiteConnection& conn, SQLiteReader* parent)
		: q(parent)
		, connection(conn) {
	}
	SQLiteReader* q;

	SQLiteConnection& connection;
	sqlite3_stmt* stmt = nullptr;
	bool hasRow = false;
	QList<SQLiteColumn> columns;
	/// Для столбца уже встретилось не-NULL значение: фактический тип найден.
	QVector<bool> hasValueType;
	long lasInsertRewind = -1;
	QString errorText;

	void refreshSchema();
	void updateColumnTypes();
	QVariant extractValue(int column) const;
	int findColumn(const QString& name) const;
};

SQLiteReader::SQLiteReader(SQLiteConnection& connection)
	: d(std::make_unique<Private>(connection, this)) {
}

SQLiteReader::~SQLiteReader() {
	finish();
}

bool SQLiteReader::exec(const QString& sql) {
	finish();

	int rc = sqlite3_prepare_v2(
		d->connection.handle(),
		sql.toUtf8().constData(),
		-1,
		&d->stmt,
		nullptr
	);

	if (rc != SQLITE_OK) {
		qWarning() << "Failed to prepare statement:" << d->connection.lastError();
		d->errorText = d->connection.lastError();
		return false;
	}

	d->refreshSchema();
	return true;
}

bool SQLiteReader::exec() {
	if (!d->stmt) {
		qWarning() << "No prepared statement";
		d->errorText = QStringLiteral("No prepared statement");
		return false;
	}

	reset();

	int rc = sqlite3_step(d->stmt);

	if (rc == SQLITE_DONE) {
		d->hasRow = false;
		d->lasInsertRewind = sqlite3_last_insert_rowid(d->connection.handle());
		d->errorText.clear();
		return true;  // Успешно для INSERT/UPDATE/DELETE
	}
	else if (rc == SQLITE_ROW) {
		// Неожиданно получили строки для не-SELECT запроса
		d->hasRow = true;
		d->lasInsertRewind = -1;
		d->updateColumnTypes();
		d->errorText.clear();
		return true;
	}
	else {
		qWarning() << "Execute error:" << d->connection.lastError();
		d->hasRow = false;
		d->lasInsertRewind = -1;
		d->errorText = d->connection.lastError();
		return false;
	}
}

bool SQLiteReader::execQuesry() {
	if (!d->stmt) {
		qWarning() << "No prepared statement";
		return false;
	}

	reset();
	return true;
}

bool SQLiteReader::prepare(const QString& sql) {
	finish();

	int rc = sqlite3_prepare_v2(
		d->connection.handle(),
		sql.toUtf8().constData(),
		-1,
		&d->stmt,
		nullptr
	);

	if (rc != SQLITE_OK) {
		qWarning() << "Failed to prepare statement:" << d->connection.lastError();
		d->errorText = d->connection.lastError();
		return false;
	}

	d->refreshSchema();
	return true;
}

void SQLiteReader::bindValue(int index, const QVariant& value) {
	if (!d->stmt) {
		return;
	}

	int rc = SQLITE_OK;

	if (value.isNull()) {
		rc = sqlite3_bind_null(d->stmt, index);
	}
	else {

		switch (value.type()) {
		case QVariant::Int:
		case QVariant::LongLong:
		rc = sqlite3_bind_int64(d->stmt, index, value.toLongLong());
		break;

		case QVariant::Double:
		rc = sqlite3_bind_double(d->stmt, index, value.toDouble());
		break;

		case QVariant::String: {
			QByteArray utf8 = value.toString().toUtf8();
			rc = sqlite3_bind_text(d->stmt, index,
				utf8.constData(), utf8.size(),
				SQLITE_TRANSIENT);
			break;
		}

		case QVariant::ByteArray: {
			QByteArray data = value.toByteArray();
			rc = sqlite3_bind_blob(d->stmt, index,
				data.constData(), data.size(),
				SQLITE_TRANSIENT);
			break;
		}

		case QVariant::Bool:
		rc = sqlite3_bind_int(d->stmt, index, value.toBool() ? 1 : 0);
		break;

		default:
		qWarning() << "Unsupported bind type:" << value.type();
		break;
		}
	}

	if (rc != SQLITE_OK) {
		qWarning() << "Failed to bind value at index" << index
			<< ":" << d->connection.lastError();
	}
}

void SQLiteReader::bindValue(const QString& name, const QVariant& value) {
	if (!d->stmt) {
		return;
	}

	QByteArray nameUtf8 = name.toUtf8();
	if (!nameUtf8.startsWith(':')) {
		nameUtf8.prepend(':');
	}

	int index = sqlite3_bind_parameter_index(d->stmt, nameUtf8.constData());
	if (index == 0) {
		qWarning() << "Parameter not found:" << name;
		return;
	}

	bindValue(index, value);
}

void SQLiteReader::bindValues(const QVariantMap& values) {
	for (auto it = values.constBegin(); it != values.constEnd(); it++) {
		// Если ключ начинается с ':', то используем как есть
		// Иначе добавляем ':'
		QString placeholder = it.key();
		if (!placeholder.startsWith(':')) {
			placeholder.prepend(':');
		}

		bindValue(placeholder, it.value());
	}	
}

void SQLiteReader::bindValues(const std::initializer_list<std::pair<QString, QVariant>>& values) {
	for (const auto& [key, value] : values) {
		QString placeholder = key;
		if (!placeholder.startsWith(':')) {
			placeholder.prepend(':');
		}

		bindValue(placeholder, value);
	}
}

void SQLiteReader::bindValuesList(const QVariantList& values) {
	for (int i = 0; i < values.size(); i++) {
		bindValue(i, values[i]);
	}
}

void SQLiteReader::clearBindings() {
	if (d->stmt) {
		sqlite3_clear_bindings(d->stmt);
	}
}

bool SQLiteReader::next() {
	if (!d->stmt) {
		d->errorText = QStringLiteral("No prepared statement");
		return false;
	}

	int rc = sqlite3_step(d->stmt);

	if (rc == SQLITE_ROW) {
		d->hasRow = true;
		d->lasInsertRewind = -1;
		d->updateColumnTypes();
		d->errorText.clear();
		return true;
	}
	else if (rc == SQLITE_DONE) {
		d->hasRow = false;
		d->lasInsertRewind = sqlite3_last_insert_rowid(d->connection.handle());
		d->errorText.clear();
		return false;
	}
	else {
		qWarning() << "Step error:" << d->connection.lastError();
		d->hasRow = false;
		d->lasInsertRewind = -1;
		d->errorText = d->connection.lastError();
		return false;
	}
}

QVariant SQLiteReader::value(int column) const {
	if (!d->hasRow || !d->stmt) {
		return QVariant();
	}

	return d->extractValue(column);
}

QVariant SQLiteReader::value(const QString& name) const {
	return value(d->findColumn(name));
}

std::unique_ptr<SQLiteSchemaReader> SQLiteReader::schema() const {
	return std::make_unique<SQLiteSchemaReader>(d->columns);
}

void SQLiteReader::Private::refreshSchema() {
	columns.clear();
	hasValueType.clear();
	if (!stmt) {
		return;
	}

	const int count = sqlite3_column_count(stmt);
	columns.reserve(count);
	hasValueType = QVector<bool>(count, false);
	for (int i = 0; i < count; i++) {
		const char* name = sqlite3_column_name(stmt, i);
		const char* declared = sqlite3_column_decltype(stmt, i);
		SQLiteColumn column;
		column.name = name ? QString::fromUtf8(name) : QString();
		column.declaredType = declared ? QString::fromUtf8(declared) : QString();
		column.type = typeFromDeclared(column.declaredType);
		columns.append(column);
	}
}

void SQLiteReader::Private::updateColumnTypes() {
	if (!stmt) {
		return;
	}

	const int count = qMin(static_cast<int>(columns.size()),
		sqlite3_column_count(stmt));
	for (int i = 0; i < count; i++) {
		const int actual = sqlite3_column_type(stmt, i);
		if (actual == SQLITE_NULL) {
			// Выражение без объявленного типа, все значения которого NULL.
			if (columns[i].declaredType.isEmpty() && !hasValueType[i]) {
				columns[i].type = SQLiteColumnType::Null;
			}
			continue;
		}
		if (hasValueType[i]) {
			continue;
		}

		columns[i].type = typeFromSqlite(actual);
		hasValueType[i] = true;
	}
}

QVariant SQLiteReader::Private::extractValue(int column) const {
	if (column == -1) {
		return QVariant();
	}

	int type = sqlite3_column_type(stmt, column);

	switch (type) {
	case SQLITE_INTEGER:
	return QVariant::fromValue(sqlite3_column_int64(stmt, column));

	case SQLITE_FLOAT:
	return sqlite3_column_double(stmt, column);

	case SQLITE_TEXT: {
		const unsigned char* text = sqlite3_column_text(stmt, column);
		int size = sqlite3_column_bytes(stmt, column);
		return QString::fromUtf8(reinterpret_cast<const char*>(text), size);
	}

	case SQLITE_BLOB: {
		const void* blob = sqlite3_column_blob(stmt, column);
		int size = sqlite3_column_bytes(stmt, column);
		return QByteArray(static_cast<const char*>(blob), size);
	}

	case SQLITE_NULL:
	default:
	return QVariant();
	}
}

int SQLiteReader::Private::findColumn(const QString& name) const {
	int index = -1;
	for (int i = 0; i < columns.size(); i++) {
		if (columns[i].name == name) {
			index = i;
			break;
		}
	}
	if (index == -1) {
		// Поиск без учета регистра
		for (int i = 0; i < columns.size(); i++) {
			if (columns[i].name.compare(name, Qt::CaseInsensitive) == 0) {
				return i;
			}
		}
		qCritical() << "Column not found: " << name << "db:" << connection.databaseName();
		return -1;
	}
	return index;
}

bool SQLiteReader::isNull(int column) const {
	if (!d->stmt || column < 0 || column >= d->columns.size()) return true;
	return sqlite3_column_type(d->stmt, column) == SQLITE_NULL;
}

bool SQLiteReader::isNull(const QString& name) const {
	return isNull(d->findColumn(name));
}

int SQLiteReader::columnCount() const {
	return d->stmt ? static_cast<int>(d->columns.size()) : 0;
}

QString SQLiteReader::columnName(int index) const {
	if (index >= 0 && index < d->columns.size()) {
		return d->columns[index].name;
	}
	return QString();
}

int SQLiteReader::columnIndex(const QString& name) const {
	return d->findColumn(name);
}

bool SQLiteReader::isValid() const {
	return d->stmt != nullptr && d->hasRow;
}

bool SQLiteReader::isActive() const {
	return d->stmt != nullptr;
}

bool SQLiteReader::hasError() const {
	return !d->errorText.isEmpty();
}

QString SQLiteReader::error() const {
	return d->errorText;
}

void SQLiteReader::reset() {
	if (d->stmt) {
		sqlite3_reset(d->stmt);
	//	sqlite3_clear_bindings(d->stmt);
		d->hasRow = false;
		d->lasInsertRewind = -1;
		d->errorText.clear();
		// Новый проход может вернуть значения других типов: тип столбца
		// снова выводится из объявления и уточняется по первому значению.
		for (int i = 0; i < d->columns.size(); i++) {
			d->columns[i].type = typeFromDeclared(d->columns[i].declaredType);
		}
		d->hasValueType.fill(false);
	}
}

void SQLiteReader::finish() {
	if (d->stmt) {
		sqlite3_reset(d->stmt);
		sqlite3_finalize(d->stmt);
		d->stmt = nullptr;
		d->hasRow = false;
		d->lasInsertRewind = -1;
		d->columns.clear();
		d->hasValueType.clear();
	}
	d->errorText.clear();
}

long SQLiteReader::lastInsert() const {
	return d->lasInsertRewind;
}
