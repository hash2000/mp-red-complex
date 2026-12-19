#pragma once
#include <QList>
#include <QString>

/// Категория значения столбца результата SQLite.
///
/// SQLite динамически типизирован: объявленный в схеме тип столбца не
/// гарантирует тип конкретного значения. Категория хранит фактический тип
/// первого не-NULL значения, а при отсутствии значений — тип, выведенный из
/// объявления столбца.
enum class SQLiteColumnType {
	Unknown,
	Integer,
	Real,
	Text,
	Blob,
	Null,
};

/// Описание столбца результата запроса.
struct SQLiteColumn {
	QString name;
	/// Объявленный тип столбца (`INTEGER`, `VARCHAR(20)`, …). Для выражений
	/// и вычисляемых столбцов пуст.
	QString declaredType;
	/// Фактический тип значения или тип, выведенный из объявленного.
	SQLiteColumnType type = SQLiteColumnType::Unknown;

	bool operator==(const SQLiteColumn& other) const = default;
};

/// Снимок схемы результата запроса: столбцы в порядке, который вернул SQLite.
///
/// Получается у `SQLiteReader::schema()`; не зависит от времени жизни
/// читателя и его оператора. Именно из него документ `database-query` берёт
/// столбцы таблицы результата, поэтому схема ответа не задаётся в UI.
class SQLiteSchemaReader {
public:
	SQLiteSchemaReader() = default;
	explicit SQLiteSchemaReader(QList<SQLiteColumn> columns);
	~SQLiteSchemaReader();

	int columnCount() const;
	bool isEmpty() const;

	QString columnName(int index) const;
	QString columnDeclaredType(int index) const;
	/// Текстовое представление типа: объявленный тип, а если его нет —
	/// каноническое имя категории (`INTEGER`, `REAL`, `TEXT`, `BLOB`, `NULL`).
	QString columnTypeName(int index) const;
	SQLiteColumnType columnType(int index) const;

	/// Столбец по индексу; для неверного индекса — пустое описание.
	SQLiteColumn column(int index) const;
	/// Все столбцы результата в логическом порядке SQLite.
	const QList<SQLiteColumn>& columns() const;

private:
	QList<SQLiteColumn> _columns;
};
