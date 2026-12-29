#pragma once
#include <QColor>
#include <QList>
#include <QString>
#include <QStringList>
#include <QWidget>
#include <QVariant>
#include <memory>

class CommandContext;

/// Группа свойств документа для панели «Свойства».
///
/// Документ отдаёт такие группы из `createPropertyGroups()`; панель показывает
/// их вложенными в раздел «Свойства документа». Например, у редактора кода это
/// «Параметры поиска», которые раскрывает значок свойств у кнопки ленты.
struct DocumentPropertyGroup {
	QString id;                 ///< стабильный идентификатор ("search")
	QString title;              ///< подпись группы
	QWidget* editor = nullptr;  ///< содержимое; nullptr — пустая группа
	bool expanded = false;      ///< раскрыта ли группа по умолчанию
};

/// Базовый класс для всех виджетов-документов.
/// Каждому DocumentWidget автоматически соответствует вкладка слева.
/// Документ связан с остальными документами через свой CommandContext
/// (`.documents.{id}`), поэтому изменение свойств и вызовы видны соседям.
///
/// Состояние документа хранится в переменных его контекста: стандартные
/// `location`, `title`, `glyph`, `modified`, `color`, `xtype`, `class.name`
/// и переменные конкретного документа (например, `path`). `location` —
/// адрес или путь, в котором работает документ; он же подсказка вкладки.
class DocumentWidget : public QWidget {
	Q_OBJECT
public:
	explicit DocumentWidget(QWidget* parent = nullptr);
	~DocumentWidget() override;

	QString title() const;
	void setTitle(const QString& title);

	/// Текст вкладки: чистый title, а при isModified() — с префиксом «*»
	/// перед названием. Сама переменная title маркера не содержит.
	QString tabTitle() const;

	QString glyph() const;               // UTF-8 значок вкладки (действующий)
	/// Явный глиф документа; пустая строка — глиф не задан, берётся из темы
	/// или глиф по умолчанию.
	void setGlyph(const QString& glyph);

	/// Стандартный глиф из темы (привязка к классу документа или xtype).
	/// Не хранится в контексте: явный глиф документа важнее.
	QString themeGlyph() const;
	void setThemeGlyph(const QString& glyph);

	/// Глиф по умолчанию, если ни документ, ни тема его не задали.
	static const QString& defaultGlyph();

	bool isModified() const;
	void setModified(bool modified);

	/// Цвет вкладки. Невалидный цвет — цвет не задан (вкладка в цвете темы).
	QColor color() const;
	void setColor(const QColor& color);

	/// Нужно ли сохранять документ в наборе восстановления после завершения
	/// приложения. По умолчанию true. Порождаемые другим документом
	/// документы получают false: их связь с родителем после перезапуска не
	/// восстанавливается, поэтому открывать их отдельно не нужно.
	bool isRestorable() const;
	void setRestorable(bool restorable);

	/// Тип документа (xtype), которым он создан: используется группировкой
	/// вкладок и подсказками. Пустая строка — тип не задан.
	QString xtype() const;
	void setXtype(const QString& xtype);

	/// Полное имя класса документа (`WidgetTypeHandler::className`): по нему
	/// тема задаёт цвет вкладки. Пустая строка — класс не задан.
	QString className() const;
	void setClassName(const QString& className);

	/// Подсказка вкладки — значение стандартной переменной `location` (адрес
	/// или путь, в котором работает документ). Пустая строка — значения нет.
	QString tabToolTip() const;

	/// Контекст документа. Может быть nullptr у документов, созданных
	/// напрямую (например, в тестах или legacy-окнах).
	std::shared_ptr<CommandContext> context() const;
	void setContext(const std::shared_ptr<CommandContext>& context);

	/// Значение переменной контекста. Если переменной нет (ни собственной,
	/// ни унаследованной), она создаётся со значением defaultValue.
	QVariant variable(const QString& name, const QVariant& defaultValue = QVariant());

	/// Записать переменную в контекст документа (false — контекст только для чтения
	/// или отсутствует).
	bool setVariable(const QString& name, const QVariant& value);

	/// true, если переменная видна в контексте (собственная или унаследованная).
	bool hasVariable(const QString& name) const;

	/// Имена переменных состояния документа: из метаданных типа
	/// (`IDocumentMetadata::variables`). Пустой список — у типа нет метаданных.
	QStringList documentVariables() const;

	/// Записать переменную состояния (UI → контекст). Пока идёт запись,
	/// `applyDocumentVariable()` не вызывается, поэтому петли обратной связи нет.
	bool setDocumentVariable(const QString& name, const QVariant& value);

	/// Зафиксировать текущее состояние интерфейса в контексте. Панель свойств
	/// вызывает перед копированием/сохранением состояния документа; документы
	/// с отложенной записью (например, fetch-api) переопределяют.
	virtual void flushDocumentVariables() {}

	/// Редактор свойств (показывается в группе «Свойства документа»).
	/// Базовая реализация возвращает QWidget с пустым QFormLayout — наследники
	/// дополняют его строками.
	virtual QWidget* createPropertiesEditor(QWidget* parent);

	/// Дополнительные группы свойств документа (например, «Параметры поиска»).
	/// Показываются вложенными в группу «Свойства документа».
	virtual QList<DocumentPropertyGroup> createPropertyGroups(QWidget* parent);

	/// Редактор свойств вкладки (заголовок, значок, цвет, тип, изменённость).
	/// Показывается в отдельной группе «Свойства вкладки».
	virtual QWidget* createTabPropertiesEditor(QWidget* parent);

	/// Открыть панель «Свойства» на этом документе и раскрыть группу
	/// (пустая строка — только показать панель). false — оболочка недоступна.
	bool showProperties(const QString& groupId = QString());

	/// Контент-тип документа, если редактор умеет его отдавать. Пустая строка —
	/// тип неизвестен (вызывающая сторона подставляет значение по умолчанию).
	virtual QString contentType() const {
		return {};
	}
	/// Применить контент-тип к редактору. false — редактор не поддерживает.
	virtual bool setContentType(const QString&) {
		return false;
	}

	/// «Обновить» (кнопка ⟳ в панели свойств)
	virtual void refresh() {}

	/// Сохранение (вызывается при закрытии изменённого документа)
	virtual bool save() {
		return true;
	}

	/// Можно ли закрыть документ (по умолчанию спрашивает при isModified())
	virtual bool maybeClose();

signals:
	void titleChanged(const QString& title);
	void glyphChanged(const QString& glyph);
	void modifiedChanged(bool modified);
	void colorChanged(const QColor& color);
	void xtypeChanged(const QString& xtype);
	void tabToolTipChanged();
	void propertiesChanged();   // попросить панель свойств перестроить редактор

protected:
	/// Документу назначен контекст: наследник читает состояние из переменных
	/// и создаёт недостающие значения по умолчанию (см. variable()).
	virtual void onContextAttached() {}

	/// Изменилась собственная переменная контекста документа.
	virtual void onContextVariableChanged(const QString& name, const QVariant& value) {
		Q_UNUSED(name);
		Q_UNUSED(value);
	}

	/// Общая настройка шрифта текста (`documents.text.font.size`,
	/// `documents.text.font.family`): вызывается после привязки контекста
	/// (`initial == true`) и при каждом её изменении в глобальном контексте
	/// (`initial == false`). При `initial` нулевой размер и пустое семейство
	/// не перекрывают локальные настройки документа; при живом изменении `0`
	/// возвращает системный размер.
	virtual void onGlobalTextFontChanged(int fontSize, const QString& fontFamily,
		bool initial);

	/// Применить общие размер и семейство шрифта к PagedTextEditor с учётом
	/// масштаба заголовков подсветки (`setFontSize`).
	static void applyTextFontToEditor(class PagedTextEditor* editor, int fontSize,
		const QString& fontFamily, bool initial);

	/// Применить переменную состояния к интерфейсу документа (контекст → UI).
	///
	/// Вызывается для переменных из метаданных типа документа
	/// (`IDocumentMetadata::variables`) при изменении их в контексте и при
	/// привязке контекста. Вместе с `setDocumentVariable()` (UI → контекст) это
	/// даёт двунаправленную связь полей документа и переменных контекста.
	virtual void applyDocumentVariable(const QString& name, const QVariant& value) {
		Q_UNUSED(name);
		Q_UNUSED(value);
	}

	void closeEvent(QCloseEvent* e) override;

private:
	void updateGlobalTextFont(bool initial);

	struct Private;
	std::unique_ptr<Private> d;
};
