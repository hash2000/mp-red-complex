#pragma once
#include "Libs/Resources/db/sqlite/sqlite_schema_reader.h"

#include <QList>
#include <QString>
#include <QWidget>

#include <memory>

class DatabasesService;
class PagedTextEditor;
class QLabel;
class QSplitter;
class QTableWidget;

/// Рабочая область документа `database-query`.
///
/// Сверху — `PagedTextEditor` с SQL-запросом, снизу — таблица результата,
/// разделённые вертикальным `QSplitter`. Виджет не знает о документе и его
/// контексте: он выполняет запрос в выбранном открытом соединении
/// `DatabasesService`, а столбцы результата берёт из `SQLiteSchemaReader`.
///
/// Порядок и ширина столбцов принадлежат пользователю: таблица запоминает
/// их перед перезаполнением и возвращает обратно, если схема результата не
/// изменилась. При изменившейся схеме порядок и ширины сбрасываются.
class DatabaseQueryWidget final : public QWidget {
	Q_OBJECT
public:
	explicit DatabaseQueryWidget(DatabasesService* databases, QWidget* parent = nullptr);
	~DatabaseQueryWidget() override;

	PagedTextEditor* editor() const;
	QSplitter* splitter() const;
	QTableWidget* resultTable() const;
	QLabel* statusLabel() const;

	/// Ключ выбранной открытой базы (из `DatabasesService::openDatabases()`).
	QString selectedDatabaseKey() const;
	void setSelectedDatabaseKey(const QString& key);

	/// Схема последнего успешно выполненного запроса.
	const QList<SQLiteColumn>& resultSchema() const;
	QString lastError() const;
	int lastRowCount() const;

	/// Выделение в виде текста: значения столбцов разделены
	/// `columnDelimiter`, строки — `rowDelimiter`. Порядок столбцов —
	/// визуальный, как в таблице.
	QString selectionAsText(const QString& columnDelimiter = QStringLiteral("\t"),
		const QString& rowDelimiter = QStringLiteral("\n")) const;
	/// Наименования столбцов выделения (заголовки таблицы) в визуальном
	/// порядке, через `delimiter`.
	QString selectedColumnNames(const QString& delimiter = QStringLiteral("\t")) const;

	/// Глиф типа столбца для заголовка таблицы результата.
	static QString typeGlyph(SQLiteColumnType type);

public slots:
	/// Выполнить в выбранном открытом соединении выделенный текст запроса,
	/// а при пустом выделении — весь текст редактора.
	bool execute();
	void clearResult();
	/// Открыть диалог разделителей и скопировать выделение в буфер обмена.
	void copySelection();
	/// Скопировать выделение с заданными разделителями (без диалога).
	void copySelectionWithDelimiters(const QString& columnDelimiter,
		const QString& rowDelimiter);
	/// Попросить документ открыть выделение в редакторе (тег
	/// `buffer-editor`); данные передаются сигналом.
	void requestOpenSelectionInEditor();

signals:
	/// Запрос выполнен (успешно или с ошибкой); message — статус или текст
	/// ошибки для строки состояния и консоли.
	void executed(bool success, int rowCount, const QString& message);
	void selectedDatabaseChanged(const QString& key);
	/// Из контекстного меню таблицы: открыть выделение в новом документе.
	void openInEditorRequested(const QString& text);

protected:
	/// Щелчки по заголовкам строк и столбцов: выделение всего столбца/строки
	/// с Shift (диапазон) и Ctrl (добавить/снять).
	bool eventFilter(QObject* watched, QEvent* event) override;

private:
	struct Private;
	std::unique_ptr<Private> d;
};
