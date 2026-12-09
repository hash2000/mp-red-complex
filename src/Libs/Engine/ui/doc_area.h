#pragma once
#include <QString>
#include <QWidget>
#include <memory>

class DocumentWidget;
class QDragEnterEvent;
class QDragMoveEvent;
class QDropEvent;

/// Рабочая область приложения — страницы открытых документов (QStackedWidget
/// внутри). Область принимает перетаскивание файлов: Qt ищет ближайшего
/// предка с acceptDrops, поэтому файл, брошенный на документ, который сброс
/// не обрабатывает, или на пустую страницу, доходит до области.
class DocumentArea : public QWidget {
	Q_OBJECT
public:
	explicit DocumentArea(QWidget* parent = nullptr);
	~DocumentArea() override;

	void addDocument(DocumentWidget* doc);      // забирает владение и активирует
	bool closeDocument(DocumentWidget* doc);    // false — пользователь отменил
	bool closeAll();
	bool closeOthers(DocumentWidget* keep);

	void setCurrentDocument(DocumentWidget* doc);
	DocumentWidget* currentDocument() const;
	QList<DocumentWidget*> documents() const;

signals:
	void documentAdded(DocumentWidget* doc);
	void documentAboutToClose(DocumentWidget* doc);
	/// doc служит только идентификатором: объект уже уничтожен.
	void documentDestroyed(DocumentWidget* doc);
	void currentDocumentChanged(DocumentWidget* doc);   // может быть nullptr
	/// Файл, брошенный мышью в область документов (абсолютный локальный путь).
	/// Для одного перетаскивания приходит один файл: первый локальный файл
	/// из списка брошенных — диалог выбора типа документа открывается для
	/// одного файла за раз.
	void fileDropped(const QString& path);

protected:
	/// Область принимает только перетаскивание локальных файлов; остальные
	/// данные (текст, элементы дерева) отдаются вложенным виджетам.
	void dragEnterEvent(QDragEnterEvent* event) override;
	void dragMoveEvent(QDragMoveEvent* event) override;
	void dropEvent(QDropEvent* event) override;

private:
	struct Private;
	std::unique_ptr<Private> d;
};
