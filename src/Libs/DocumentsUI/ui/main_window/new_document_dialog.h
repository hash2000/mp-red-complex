#pragma once
#include <QColor>
#include <QDialog>
#include <QMap>
#include <QStringList>
#include <QVariant>

#include <memory>

class WidgetRegistry;
class CommandContext;

/// Диалог создания документа. Слева — поиск по xtype/имени класса и список
/// зарегистрированных типов, справа — сведения о типе, параметры создания
/// (name, glyph, title) и обязательные переменные выбранного документа.
///
/// Переменные берутся из IDocumentMetadata, зарегистрированных в WidgetRegistry
/// для класса документа. У переменной может быть несколько mime-типов;
/// по основному из них выбирается редактор значения в PropertiesListWidget.
///
/// Документ создаёт вызывающая сторона (MainWindow::Private::newDocument):
/// диалог лишь возвращает выбранные значения. Для типа-синглтона имя
/// всегда равно xtype и не редактируется.
class NewDocumentDialog : public QDialog {
	Q_OBJECT
public:
	/// Что искать в списке типов документов.
	enum class SearchField {
		ClassOrXtype,      ///< имя класса или xtype (поведение по умолчанию)
		DocumentVariable,  ///< имя переменной из метаданных документа
	};

	/// Как сравнивать строку поиска.
	enum class SearchMatch {
		Contains,          ///< по вхождению (по умолчанию)
		Exact,             ///< по точному совпадению
	};

	/// @param registry реестр типов виджетов: список типов, значения по умолчанию
	///        и метаданные документов
	/// @param context контекст, в котором создаётся документ; из него читаются
	///        начальные значения переменных (может быть nullptr)
	NewDocumentDialog(WidgetRegistry* registry, const std::shared_ptr<CommandContext>& context,
		QWidget* parent = nullptr);
	~NewDocumentDialog() override;

	/// Задать фильтр списка типов. Можно вызывать до exec(): например,
	/// открытие файла ищет `path` по точному совпадению среди переменных
	/// метаданных, чтобы показать только документы, умеющие работать с файлами.
	void setSearchFilter(SearchField field, SearchMatch match, const QString& text);
	SearchField searchField() const;
	SearchMatch searchMatch() const;
	QString searchText() const;

	/// Ограничить список типов тегами классов. Теги читаются из базы
	/// `documents`; если сервис недоступен, фильтр не применяется. Вызывать
	/// до exec(): выбранный первый тег показывается в фильтре диалога.
	void setTagFilter(const QStringList& tags);
	QStringList tagFilter() const;

	/// Задать значения переменных заранее (например, путь перетаскиваемого
	/// файла для переменной `path`). Вызывать до exec(): заданное значение
	/// заменяет значение из контекста, показывается в редакторе сразу и
	/// входит в variables(); для переменных, которых нет у типа, значение
	/// не применяется.
	void setVariableValues(const QVariantMap& values);

	QString documentType() const;    ///< xtype выбранного типа
	QString documentName() const;    ///< имя (id) документа
	QString documentTitle() const;   ///< подпись документа
	QString documentGlyph() const;   ///< иконка UTF-8
	/// Цвет вкладки из параметров диалога; невалидный — цвет из темы.
	QColor documentColor() const;
	bool isSingletone() const;       ///< выбран тип-синглтон

	/// Обязательные переменные выбранного документа: при создании они
	/// записываются в его контекст до инициализации. Выбранный цвет вкладки
	/// передаётся переменной `color`.
	QVariantMap variables() const;

	/// Mime-типы переменных документа (по имени). Передаются в контекст
	/// создаваемого документа вместе со значениями; у переменной может быть
	/// несколько mime-типов (например, тип значения и пометка shared).
	QMap<QString, QStringList> variableMimeTypes() const;

private:
	class Private;
	std::unique_ptr<Private> d;
};
