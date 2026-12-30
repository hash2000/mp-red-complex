#pragma once
#include "Libs/DocumentsUI/scripting/widgets/i_document_metadata.h"
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <QString>

#include <memory>

class Board;
class BoardHeaderCard;
class BoardRecentFilesService;
class BoardView;
class CollabService;
class CollabHostService;
class CollabWhiteboardWidget;
class DatabasesService;
class QCloseEvent;

/// Документ доски (xtype collab-whiteboard): холст, лента и сохранение в
/// отдельную базу типа `board` или буфер контекста.
///
/// Онлайн- и оффлайн-доска — один и тот же документ. Сейчас содержимое
/// хранится локально; позже к нему сможет подключиться общий доступ.
class CollabWhiteboardDocument final : public DocumentWidget {
	Q_OBJECT
public:
	CollabWhiteboardDocument(CollabService* service, DatabasesService* databases,
		BoardRecentFilesService* recentFiles, QWidget* parent = nullptr,
		CollabHostService* host = nullptr, const QString& collabServiceId = {},
		const QString& collabDocumentId = {});
	~CollabWhiteboardDocument() override;

	CollabWhiteboardWidget* widget() const;
	Board* board() const;
	BoardView* boardView() const;

	void newBoard();
	bool openFile(const QString& path);
	bool openBuffer(const QString& name);
	bool saveToBuffer(const QString& name, QString* error = nullptr);

	bool save() override;
	bool saveAs();
	void refresh() override;

	QWidget* createPropertiesEditor(QWidget* parent) override;
	QList<DocumentPropertyGroup> createPropertyGroups(QWidget* parent) override;

protected:
	bool eventFilter(QObject* watched, QEvent* event) override;
	void onContextAttached() override;
	void onContextVariableChanged(const QString& name, const QVariant& value) override;
	bool maybeClose() override;
	void closeEvent(QCloseEvent* event) override;

private:
	QWidget* createActiveObjectEditor(QWidget* parent);
	struct Private;
	std::unique_ptr<Private> d;
};

/// Метаданные типа: путь к файлу базы доски; он же — подсказка вкладки.
class CollabWhiteboardDocumentMetadata final : public IDocumentMetadata {
public:
	QList<DocumentVariable> variables() const override;
	QStringList restoreVariables() const override;
};
