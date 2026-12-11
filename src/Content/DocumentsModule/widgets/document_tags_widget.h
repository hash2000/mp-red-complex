#pragma once
#include <QList>
#include <QPair>
#include <QStringList>
#include <QWidget>

class IDocumentTags;
class QComboBox;
class QLabel;
class QLineEdit;

/// Редактор тегов класса документа.
///
/// Слева — список зарегистрированных типов, под ним поле тегов через запятую
/// и кнопки сохранения/перечитывания. Виджет не знает о документе: владелец
/// передаёт сервис тегов и список типов и решает, когда сохранять.
class DocumentTagsWidget : public QWidget {
	Q_OBJECT
public:
	explicit DocumentTagsWidget(QWidget* parent = nullptr);
	~DocumentTagsWidget() override;

	/// Сервис тегов; nullptr — редактирование недоступно.
	void setTagsService(IDocumentTags* service);

	/// Типы документов: пары «полное имя класса, xtype».
	void setDocumentTypes(const QList<QPair<QString, QString>>& types);

	/// Выбрать класс по полному имени; пустое имя — первый тип.
	void selectClass(const QString& className);
	QString selectedClass() const;

	/// Прочитать теги выбранного класса из базы.
	void reload();
	/// Сохранить теги выбранного класса; false — ошибка (см. statusText).
	bool save(QString* error = nullptr);

	QString statusText() const;

signals:
	/// Пользователь изменил набор тегов в поле ввода.
	void changed();
	/// Пользователь выбрал другой класс документа.
	void classChanged(const QString& className);
	/// Пользователь нажал «Сохранить».
	void saveRequested();

private:
	void updateActions();
	QStringList parsedTags() const;

	IDocumentTags* _service = nullptr;
	QComboBox* _classCombo = nullptr;
	QLineEdit* _tagsEdit = nullptr;
	QLabel* _hint = nullptr;
	QLabel* _status = nullptr;
	QStringList _loadedTags;
	bool _updating = false;
};
