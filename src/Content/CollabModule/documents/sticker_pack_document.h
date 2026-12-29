#pragma once
#include "Libs/DocumentsUI/ui/doc_widget.h"

#include <QString>
#include <QStringList>

#include <memory>

class StickerPackService;

/// Документ стикер-паков (`xtype collab-sticker-pack`).
///
/// Показывает риббон (`DocumentRibbon`) с кнопками «Новый пак», «Открыть»,
/// «Сохранить», комбо паков и группами «Стикеры» и «Обмен». Документ работает
/// со своей целью хранения (`StickerPackService` экземпляра документа):
/// открытая база или стандартная `stickers` профиля; чат всегда использует
/// стандартную базу. Базы стикер-паков не шифруются.
///
/// Изменения (добавление, удаление, параметры, новый пак) накапливаются в
/// рабочей модели документа и попадают в базу по кнопке «Сохранить» (`save()`);
/// при закрытии изменённого документа `maybeClose()` предлагает сохранить.
class StickerPackDocument final : public DocumentWidget {
	Q_OBJECT

public:
	explicit StickerPackDocument(StickerPackService* service,
		QWidget* parent = nullptr);
	~StickerPackDocument() override;

	void refresh() override;
	bool save() override;
	QWidget* createPropertiesEditor(QWidget* parent) override;

	QString currentPackId() const;
	/// Абсолютный путь открытой базы или пустая строка для стандартной базы.
	QString currentDatabasePath() const;

	bool openDatabase(const QString& dbFilePath);
	bool createNewPack(const QString& code, const QString& title,
		const QString& description);
	void openNewPackDialog();

	bool addStickerFiles(const QStringList& filePaths);
	bool pasteFromClipboard();
	bool cutSelectedStickers();
	bool removeSelectedStickers();
	/// Переименовывает стикер в рабочей модели (применится к базе при save()).
	bool renameSticker(const QString& stickerId, const QString& newName);
	/// Показывает диалог переименования для `stickerId` (пусто — выделенного).
	bool renameStickerDialog(const QString& stickerId = {});
	/// Экспортирует выделенные стикеры, а при пустом выделении — все стикеры.
	bool exportToArchive(const QString& zipPath);
	bool importFromArchive(const QString& zipPath);

	void showStickerContextMenu(const QPoint& globalPos);

	bool eventFilter(QObject* watched, QEvent* event) override;

protected:
	void onContextAttached() override;
	void showEvent(QShowEvent* event) override;

private:
	struct Private;
	std::unique_ptr<Private> d;
};
