#include "Content/CollabModule/documents/sticker_pack_document.h"

#include "Content/CollabModule/documents/sticker_pack_document/new_sticker_pack_dialog.h"
#include "Content/CollabModule/documents/sticker_pack_document/rename_sticker_dialog.h"
#include "Content/CollabModule/services/sticker_pack_service.h"

#include "Content/DatabaseModule/services/databases_service.h"
#include "Libs/BaseWidgets/ribbon/document_ribbon.h"
#include "Libs/BaseWidgets/ribbon/ribbon_button.h"
#include "Libs/Resources/db/sqlite/sqlite_connection.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"

#include <QAction>
#include <QApplication>
#include <QCryptographicHash>
#include <QBuffer>
#include <QClipboard>
#include <QComboBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMimeDatabase>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSet>
#include <QShortcut>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

namespace {

constexpr const char* kStickerClipboardMime =
	"application/x-redcomplex-stickers+json";
constexpr int kPreviewSize = 96;

QStringList localImagePaths(const QMimeData* mime) {
	QStringList result;
	if (!mime || !mime->hasUrls()) {
		return result;
	}
	for (const auto& url : mime->urls()) {
		if (!url.isLocalFile()) {
			continue;
		}
		const QString path = url.toLocalFile();
		if (StickerPackService::isSupportedStickerFile(path)) {
			result.append(path);
		}
	}
	return result;
}

QPixmap makePreview(const QByteArray& bytes) {
	QPixmap pixmap;
	if (bytes.isEmpty() || !pixmap.loadFromData(bytes)) {
		return QPixmap();
	}
	if (pixmap.width() > kPreviewSize || pixmap.height() > kPreviewSize) {
		pixmap = pixmap.scaled(kPreviewSize, kPreviewSize, Qt::KeepAspectRatio,
			Qt::SmoothTransformation);
	}
	return pixmap;
}

QPixmap videoPlaceholderPixmap() {
	static const QPixmap cached = []() {
		QPixmap p(kPreviewSize, kPreviewSize);
		p.fill(Qt::transparent);
		QPainter painter(&p);
		painter.setRenderHint(QPainter::Antialiasing, true);
		painter.setPen(Qt::NoPen);
		painter.setBrush(QColor(38, 42, 50));
		painter.drawRoundedRect(QRectF(4, 8, kPreviewSize - 8, kPreviewSize - 16), 8, 8);
		painter.setBrush(QColor(97, 175, 239));
		QPolygonF tri;
		tri << QPointF(40, 30) << QPointF(68, 48) << QPointF(40, 66);
		painter.drawPolygon(tri);
		return p;
	}();
	return cached;
}

QString mimeForStickerPath(const QString& path) {
	const QString suffix = QFileInfo(path).suffix().toLower();
	static const QHash<QString, QString> map = {
		{ QStringLiteral("mp4"), QStringLiteral("video/mp4") },
		{ QStringLiteral("m4v"), QStringLiteral("video/mp4") },
		{ QStringLiteral("webm"), QStringLiteral("video/webm") },
		{ QStringLiteral("mkv"), QStringLiteral("video/x-matroska") },
		{ QStringLiteral("mov"), QStringLiteral("video/quicktime") },
		{ QStringLiteral("gif"), QStringLiteral("image/gif") },
		{ QStringLiteral("png"), QStringLiteral("image/png") },
		{ QStringLiteral("jpg"), QStringLiteral("image/jpeg") },
		{ QStringLiteral("jpeg"), QStringLiteral("image/jpeg") },
	};
	return map.value(suffix, QMimeDatabase().mimeTypeForFile(path).name());
}

bool lineEditHasFocus() {
	const QWidget* focus = QApplication::focusWidget();
	return focus && (qobject_cast<const QLineEdit*>(focus) != nullptr);
}

} // namespace

struct StickerPackDocument::Private {
	struct WorkingSticker {
		QString id;
		QString name;
		QString emoji;
		QString mediaHash;
		QString mime = QStringLiteral("image/png");
		qint64 durationMs = 0;
		int width = 0;
		int height = 0;
		QByteArray bytes;
		QPixmap preview;
	};

	StickerPackDocument* q = nullptr;
	std::unique_ptr<StickerPackService> service;
	DatabasesService* databases = nullptr;

	DocumentRibbon* ribbon = nullptr;
	QComboBox* packCombo = nullptr;
	QListWidget* stickersList = nullptr;
	RibbonButton* newButton = nullptr;
	RibbonButton* openButton = nullptr;
	RibbonButton* saveButton = nullptr;
	RibbonButton* addButton = nullptr;
	RibbonButton* pasteButton = nullptr;
	RibbonButton* renameButton = nullptr;
	RibbonButton* deleteButton = nullptr;
	RibbonButton* exportButton = nullptr;
	RibbonButton* importButton = nullptr;

	QString currentPackId;
	QString packName;
	QString packTitle;
	QString packDescription;
	QVector<WorkingSticker> items;
	bool loading = false;
	int retryAttempts = 0;

	CommandController* controller() const {
		return q->context() ? q->context()->commandController() : nullptr;
	}

	void printInfo(const QString& text) {
		if (auto* c = controller()) {
			c->print(text);
		}
	}
	void printSuccess(const QString& text) {
		if (auto* c = controller()) {
			c->printSuccess(text);
		}
	}
	void printWarning(const QString& text) {
		if (auto* c = controller()) {
			c->printWarning(text);
		}
		else {
			qWarning() << text;
		}
	}
	void printError(const QString& text) {
		if (auto* c = controller()) {
			c->printError(text);
		}
		else {
			qWarning() << text;
		}
	}

	void markModified() {
		q->setModified(true);
	}

	QString databasePath() const {
		return service ? service->databasePath() : QString();
	}

	QString uniqueWorkingName(const QString& base, const QString& excludeId = {}) const {
		QSet<QString> taken;
		for (const auto& item : items) {
			if (item.id != excludeId) {
				taken.insert(item.name.toLower());
			}
		}
		const QString clean = StickerPackService::sanitizeStickerName(base);
		if (!taken.contains(clean.toLower())) {
			return clean;
		}
		for (int n = 2; n < 100000; n++) {
			const QString suffix = QStringLiteral("_%1").arg(n);
			const QString candidate = clean.left(48 - suffix.size()) + suffix;
			if (!taken.contains(candidate.toLower())) {
				return candidate;
			}
		}
		return clean;
	}

	bool confirmDiscard() {
		if (!q->isModified()) {
			return true;
		}
		return q->maybeClose();
	}

	void updateContextLocation() {
		if (auto ctx = q->context()) {
			ctx->setVariable(QStringLiteral("location"),
				databasePath().isEmpty()
					? QStringLiteral("stickers://default")
					: databasePath());
			ctx->setVariable(QStringLiteral("sticker.pack"), currentPackId);
		}
		if (!packTitle.isEmpty()) {
			q->setTitle(packTitle);
		}
	}

	void createRibbon() {
		ribbon = new DocumentRibbon(q);
		ribbon->setObjectName(QStringLiteral("StickerPackRibbon"));

		auto* packGroup = ribbon->addGroup(QStringLiteral("Пак"));
		newButton = ribbon->addButton(packGroup, QStringLiteral("🗋"),
			QStringLiteral("Новый пак"));
		newButton->setObjectName(QStringLiteral("StickerPackNewButton"));
		QObject::connect(newButton, &RibbonButton::clicked, q, [this] {
			openNewPackDialogAction();
		});

		openButton = ribbon->addButton(packGroup, QStringLiteral("📂"),
			QStringLiteral("Открыть"));
		openButton->setObjectName(QStringLiteral("StickerPackOpenButton"));
		QObject::connect(openButton, &RibbonButton::clicked, q, [this] {
			const QString path = QFileDialog::getOpenFileName(q,
				QStringLiteral("Открыть базу стикер-паков"), QString(),
				QStringLiteral("Базы данных (*.db *.sqlite *.sqlite3);;Все файлы (*.*)"));
			if (!path.isEmpty()) {
				q->openDatabase(path);
			}
		});
		openButton->setPropertiesGroup(QString());
		auto* openMenu = new QMenu(openButton);
		openMenu->setObjectName(QStringLiteral("StickerPackOpenMenu"));
		auto* standardAction = openMenu->addAction(QStringLiteral("Стандартная база"));
		standardAction->setObjectName(QStringLiteral("StickerPackOpenDefaultAction"));
		QObject::connect(standardAction, &QAction::triggered, q, [this] {
			q->openDatabase(QString());
		});
		auto* fileAction = openMenu->addAction(QStringLiteral("Открыть файл базы…"));
		QObject::connect(fileAction, &QAction::triggered, q, [this] {
			const QString path = QFileDialog::getOpenFileName(q,
				QStringLiteral("Открыть базу стикер-паков"), QString(),
				QStringLiteral("Базы данных (*.db *.sqlite *.sqlite3);;Все файлы (*.*)"));
			if (!path.isEmpty()) {
				q->openDatabase(path);
			}
		});
		openButton->mainButton()->setMenu(openMenu);
		openButton->mainButton()->setPopupMode(QToolButton::MenuButtonPopup);

		saveButton = ribbon->addButton(packGroup, QStringLiteral("💾"),
			QStringLiteral("Сохранить"));
		saveButton->setObjectName(QStringLiteral("StickerPackSaveButton"));
		QObject::connect(saveButton, &RibbonButton::clicked, q, [this] {
			q->save();
		});

		packCombo = new QComboBox(packGroup->parentWidget());
		packCombo->setObjectName(QStringLiteral("StickerPackSelector"));
		packCombo->setToolTip(QStringLiteral("Набор паков открытой базы"));
		packCombo->setMinimumContentsLength(14);
		packCombo->setMaxVisibleItems(20);
		packCombo->setSizeAdjustPolicy(
			QComboBox::AdjustToMinimumContentsLengthWithIcon);
		packCombo->setMinimumWidth(170);
		packCombo->setMaximumWidth(260);
		packGroup->addWidget(packCombo);
		QObject::connect(packCombo, &QComboBox::activated, q, [this](int index) {
			onPackComboActivated(index);
		});

		auto* stickersGroup = ribbon->addGroup(QStringLiteral("Стикеры"));
		addButton = ribbon->addButton(stickersGroup, QStringLiteral("➕"),
			QStringLiteral("Добавить"));
		addButton->setObjectName(QStringLiteral("StickerPackAddButton"));
		auto* addMenu = new QMenu(addButton);
		addMenu->setObjectName(QStringLiteral("StickerPackAddMenu"));
		auto* addFilesAction = addMenu->addAction(QStringLiteral("Добавить…"));
		addFilesAction->setObjectName(QStringLiteral("StickerPackAddFilesAction"));
		QObject::connect(addFilesAction, &QAction::triggered, q, [this] {
			openAddFilesDialog();
		});
		addButton->mainButton()->setMenu(addMenu);
		addButton->mainButton()->setPopupMode(QToolButton::MenuButtonPopup);
		QObject::connect(addButton, &RibbonButton::clicked, q, [this] {
			openAddFilesDialog();
		});

		pasteButton = ribbon->addButton(stickersGroup, QStringLiteral("📋"),
			QStringLiteral("Вставить"));
		pasteButton->setObjectName(QStringLiteral("StickerPackPasteButton"));
		auto* pasteMenu = new QMenu(pasteButton);
		pasteMenu->setObjectName(QStringLiteral("StickerPackPasteMenu"));
		auto* pasteClipboardAction = pasteMenu->addAction(
			QStringLiteral("Вставить из буфера"));
		pasteClipboardAction->setObjectName(QStringLiteral("StickerPackPasteClipboardAction"));
		QObject::connect(pasteClipboardAction, &QAction::triggered, q, [this] {
			q->pasteFromClipboard();
		});
		pasteButton->mainButton()->setMenu(pasteMenu);
		pasteButton->mainButton()->setPopupMode(QToolButton::MenuButtonPopup);
		QObject::connect(pasteButton, &RibbonButton::clicked, q, [this] {
			q->pasteFromClipboard();
		});

		renameButton = ribbon->addButton(stickersGroup, QStringLiteral("✏"),
			QStringLiteral("Переименовать"));
		renameButton->setObjectName(QStringLiteral("StickerPackRenameButton"));
		QObject::connect(renameButton, &RibbonButton::clicked, q, [this] {
			q->renameStickerDialog(QString());
		});

		deleteButton = ribbon->addButton(stickersGroup, QStringLiteral("🗑"),
			QStringLiteral("Удалить"));
		deleteButton->setObjectName(QStringLiteral("StickerPackDeleteButton"));
		QObject::connect(deleteButton, &RibbonButton::clicked, q, [this] {
			q->removeSelectedStickers();
		});

		auto* exchangeGroup = ribbon->addGroup(QStringLiteral("Обмен"));
		exportButton = ribbon->addButton(exchangeGroup, QStringLiteral("📤"),
			QStringLiteral("Экспорт"));
		exportButton->setObjectName(QStringLiteral("StickerPackExportButton"));
		exportButton->mainButton()->setToolTip(QStringLiteral(
			"Экспорт: выделенные стикеры, или все, если ничего не выбрано"));
		QObject::connect(exportButton, &RibbonButton::clicked, q, [this] {
			const QString path = QFileDialog::getSaveFileName(q,
				QStringLiteral("Экспорт стикеров"), QStringLiteral("stickers.zip"),
				QStringLiteral("Архивы ZIP (*.zip)"));
			if (!path.isEmpty()) {
				q->exportToArchive(path);
			}
		});

		importButton = ribbon->addButton(exchangeGroup, QStringLiteral("📥"),
			QStringLiteral("Импорт"));
		importButton->setObjectName(QStringLiteral("StickerPackImportButton"));
		QObject::connect(importButton, &RibbonButton::clicked, q, [this] {
			const QString path = QFileDialog::getOpenFileName(q,
				QStringLiteral("Импорт стикер-пака"), QString(),
				QStringLiteral("Архивы ZIP (*.zip)"));
			if (!path.isEmpty()) {
				q->importFromArchive(path);
			}
		});
	}

	void setupShortcuts() {
		const auto addShortcut = [this](const QKeySequence& key,
			std::function<void()> action) {
			auto* shortcut = new QShortcut(key, q);
			shortcut->setContext(Qt::WidgetWithChildrenShortcut);
			QObject::connect(shortcut, &QShortcut::activated, q,
				[this, action]() {
					if (!lineEditHasFocus()) {
						action();
					}
				});
		};

		addShortcut(QKeySequence(QKeySequence::Delete),
			[this] { q->removeSelectedStickers(); });
		addShortcut(QKeySequence(Qt::Key_Backspace),
			[this] { q->removeSelectedStickers(); });
		addShortcut(QKeySequence(QKeySequence::Cut),
			[this] { q->cutSelectedStickers(); });
		addShortcut(QKeySequence(QKeySequence::Paste),
			[this] { q->pasteFromClipboard(); });
		addShortcut(QKeySequence(Qt::ShiftModifier | Qt::Key_Insert),
			[this] { q->pasteFromClipboard(); });
		addShortcut(QKeySequence(QKeySequence::SelectAll),
			[this] { stickersList->selectAll(); });
	}

	void onPackComboActivated(int index) {
		if (loading || index < 0) {
			return;
		}
		const QString targetId = packCombo->itemData(index).toString();
		if (targetId.isEmpty() || targetId == currentPackId) {
			return;
		}
		if (!confirmDiscard()) {
			const QSignalBlocker blocker(packCombo);
			const int oldIndex = packCombo->findData(currentPackId);
			packCombo->setCurrentIndex(oldIndex);
			return;
		}
		loadPackFromDb(targetId, false);
	}

	void openNewPackDialogAction() {
		NewStickerPackDialog dialog(q, false);
		const QString suggested = QStringLiteral("pack_")
			+ QUuid::createUuid().toString(QUuid::WithoutBraces).left(6);
		dialog.setParams(suggested, QStringLiteral("Стикер-пак"), QString());
		if (dialog.exec() == QDialog::Accepted) {
			q->createNewPack(dialog.packCode(), dialog.packTitle(),
				dialog.packDescription());
		}
	}

	void openAddFilesDialog() {
		const QStringList files = QFileDialog::getOpenFileNames(q,
			QStringLiteral("Добавить картинки в стикер-пак"), QString(),
			QStringLiteral("Стикеры — картинки, gif и видео (*.png *.jpg *.jpeg *.bmp *.gif *.webp *.svg *.mp4 *.m4v *.webm *.mkv *.mov);;Все файлы (*.*)"));
		if (!files.isEmpty()) {
			q->addStickerFiles(files);
		}
	}

	void refreshCombo(const QString& selectedPackId) {
		if (!packCombo || !service) {
			return;
		}
		const QSignalBlocker blocker(packCombo);
		packCombo->clear();
		const auto all = service->packs();
		for (const auto& pack : all) {
			const QString title = pack.title.isEmpty() ? pack.name : pack.title;
			packCombo->addItem(QStringLiteral("%1 (%2)").arg(title, pack.name),
				pack.id);
		}
		packCombo->setPlaceholderText(selectedPackId.isEmpty()
			? QStringLiteral("Новый пак (не сохранён)")
			: QStringLiteral("Выберите пак"));
		const int index = selectedPackId.isEmpty()
			? -1 : packCombo->findData(selectedPackId);
		packCombo->setCurrentIndex(index);
		const QString where = databasePath().isEmpty()
			? QStringLiteral("стандартная база stickers")
			: databasePath();
		packCombo->setToolTip(QStringLiteral("Паки в базе: %1").arg(where));
	}

	void rebuildListItems(const QSet<QString>* selectIds = nullptr) {
		const QSignalBlocker blocker(stickersList);
		stickersList->clear();
		for (const auto& sticker : items) {
			QString label = QStringLiteral(":%1:").arg(sticker.name);
			if (!sticker.emoji.isEmpty()) {
				label = sticker.emoji + QLatin1Char(' ') + label;
			}
			const QPixmap iconPixmap = sticker.preview.isNull()
				? videoPlaceholderPixmap() : sticker.preview;
			auto* item = new QListWidgetItem(QIcon(iconPixmap), label,
				stickersList);
			item->setData(Qt::UserRole, sticker.id);
			item->setToolTip(QStringLiteral(":%1:").arg(sticker.name));
			item->setSizeHint(QSize(128, 130));
			if (selectIds && selectIds->contains(sticker.id)) {
				item->setSelected(true);
			}
		}
	}

	QString renameTargetId(const QString& explicitId) const {
		if (!explicitId.isEmpty()) {
			return explicitId;
		}
		const auto selected = stickersList->selectedItems();
		if (!selected.isEmpty()) {
			return selected.first()->data(Qt::UserRole).toString();
		}
		if (auto* current = stickersList->currentItem()) {
			return current->data(Qt::UserRole).toString();
		}
		return QString();
	}

	QSet<QString> selectedIds() const {
		QSet<QString> result;
		for (const auto* item : stickersList->selectedItems()) {
			result.insert(item->data(Qt::UserRole).toString());
		}
		return result;
	}

	void loadPackFromDb(const QString& packId, bool keepSelection) {
		if (!service) {
			return;
		}
		const auto pack = service->findPack(packId);
		if (!pack) {
			return;
		}
		const QSet<QString> selection = keepSelection ? selectedIds() : QSet<QString>();
		loading = true;
		currentPackId = pack->id;
		packName = pack->name;
		packTitle = pack->title;
		packDescription = pack->description;
		items.clear();

		const auto stickers = service->packStickers(pack->id, true);
		items.reserve(stickers.size());
		for (const auto& s : stickers) {
			WorkingSticker item;
			item.id = s.id;
			item.name = s.name;
			item.emoji = s.emoji;
			item.mediaHash = s.mediaHash;
			item.mime = s.mime;
			item.durationMs = s.durationMs;
			item.width = s.width;
			item.height = s.height;
			item.bytes = s.data;
			item.preview = s.mime.startsWith(QStringLiteral("video/"))
				? videoPlaceholderPixmap() : makePreview(item.bytes);
			items.append(item);
		}
		refreshCombo(pack->id);
		rebuildListItems(&selection);
		loading = false;
		q->setModified(false);
		updateContextLocation();
		emit q->propertiesChanged();
		ensureThumbnailsLoaded();
	}

	void startDraft(const QString& code, const QString& title,
		const QString& description, bool modified) {
		loading = true;
		currentPackId.clear();
		packName = code.trimmed();
		packTitle = title.trimmed().isEmpty() ? packName : title.trimmed();
		packDescription = description.trimmed();
		items.clear();
		refreshCombo(QString());
		rebuildListItems();
		loading = false;
		q->setModified(modified);
		updateContextLocation();
		emit q->propertiesChanged();
	}

	int refreshThumbnails() {
		if (loading) {
			return 0;
		}
		int missing = 0;
		const bool rowLayoutMatches = stickersList->count() == items.size();
		for (int i = 0; i < items.size(); i++) {
			auto& sticker = items[i];
			if (!sticker.preview.isNull()) {
				continue;
			}
			sticker.preview = sticker.mime.startsWith(QStringLiteral("video/"))
				? videoPlaceholderPixmap() : makePreview(sticker.bytes);
			if (sticker.preview.isNull()) {
				missing++;
			}
			else if (rowLayoutMatches && stickersList->item(i)) {
				stickersList->item(i)->setIcon(QIcon(sticker.preview));
			}
		}
		return missing;
	}

	void scheduleRetry() {
		static const int delaysMs[] = { 1000, 2000, 4000, 8000, 15000, 30000 };
		if (retryAttempts >= 6) {
			return;
		}
		const int delay = delaysMs[retryAttempts++];
		QTimer::singleShot(delay, q, [this] { refreshThumbnails(); });
	}

	void ensureThumbnailsLoaded() {
		retryAttempts = 0;
		if (refreshThumbnails() > 0) {
			scheduleRetry();
		}
	}

	bool addStickerBytes(const QByteArray& bytes, const QString& mime,
		const QString& suggestedName, const QString& emoji, WorkingSticker* out) {
		if (bytes.isEmpty() || bytes.size() > StickerPackService::kMaxStickerBytes) {
			printError(QStringLiteral("Файл стикера пуст или превышает допустимый размер."));
			return false;
		}
		QString cleanMime = mime.trimmed().toLower();
		if (cleanMime.isEmpty()) {
			cleanMime = QMimeDatabase().mimeTypeForData(bytes).name();
		}
		int width = 0;
		int height = 0;
		QPixmap preview;
		if (cleanMime.startsWith(QStringLiteral("image/"))) {
			const QImage image = QImage::fromData(bytes);
			if (image.isNull() && cleanMime != QLatin1String("image/svg+xml")) {
				printWarning(QStringLiteral("Пропущен файл: формат не является картинкой (%1).")
					.arg(suggestedName));
				return false;
			}
			width = image.width();
			height = image.height();
			preview = makePreview(bytes);
		}
		else if (cleanMime.startsWith(QStringLiteral("video/"))) {
			preview = videoPlaceholderPixmap();
		}
		else {
			printWarning(QStringLiteral("Стикер должен быть картинкой, gif или видео: %1").arg(suggestedName));
			return false;
		}
		WorkingSticker item;
		item.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
		item.name = uniqueWorkingName(StickerPackService::sanitizeStickerName(suggestedName));
		item.emoji = emoji;
		// Хеш считается один раз при добавлении и переиспользуется при save().
		item.mediaHash = QString::fromLatin1(QCryptographicHash::hash(bytes,
			QCryptographicHash::Sha256).toHex());
		item.mime = cleanMime;
		item.width = width;
		item.height = height;
		item.bytes = bytes;
		item.preview = preview;
		if (out) {
			*out = item;
		}
		items.append(item);
		return true;
	}

	bool pasteBytesAsSticker(const QByteArray& bytes, const QString& mime,
		const QString& baseName) {
		WorkingSticker created;
		if (!addStickerBytes(bytes, mime, baseName, QString(), &created)) {
			return false;
		}
		rebuildListItems();
		markModified();
		return true;
	}
};

StickerPackDocument::StickerPackDocument(StickerPackService* service,
	QWidget* parent)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	setObjectName(QStringLiteral("StickerPackDocumentRoot"));
	setMinimumSize(320, 240);

	if (service) {
		// Документ владеет своим экземпляром сервиса для выбранной базы; чат
		// продолжает пользоваться общим сервисом стандартной базы.
		d->service = std::make_unique<StickerPackService>(service->databasesService(),
			service->mediaStore(), nullptr, QString());
		d->databases = service->databasesService();
	}

	auto* rootLayout = new QVBoxLayout(this);
	rootLayout->setContentsMargins(0, 0, 0, 0);
	rootLayout->setSpacing(0);
	d->createRibbon();
	rootLayout->addWidget(d->ribbon, 0);

	d->stickersList = new QListWidget(this);
	d->stickersList->setObjectName(QStringLiteral("StickerPackList"));
	d->stickersList->setViewMode(QListView::IconMode);
	d->stickersList->setResizeMode(QListView::Adjust);
	d->stickersList->setMovement(QListView::Static);
	d->stickersList->setDragDropMode(QAbstractItemView::NoDragDrop);
	d->stickersList->setIconSize(QSize(kPreviewSize, kPreviewSize));
	d->stickersList->setSpacing(6);
	d->stickersList->setSelectionMode(QAbstractItemView::ExtendedSelection);
	d->stickersList->setSelectionRectVisible(true);
	d->stickersList->setContextMenuPolicy(Qt::CustomContextMenu);
	d->stickersList->setAcceptDrops(true);
	d->stickersList->viewport()->setAcceptDrops(true);
	d->stickersList->installEventFilter(this);
	d->stickersList->viewport()->installEventFilter(this);
	rootLayout->addWidget(d->stickersList, 1);

	d->setupShortcuts();

	connect(d->stickersList, &QListWidget::customContextMenuRequested, this,
		[this](const QPoint& pos) {
			showStickerContextMenu(d->stickersList->mapToGlobal(pos));
		});
	connect(d->stickersList, &QListWidget::itemDoubleClicked, this,
		[this](QListWidgetItem* item) {
			if (item) {
				renameStickerDialog(item->data(Qt::UserRole).toString());
			}
		});

	if (d->service) {
		connect(d->service.get(), &StickerPackService::packsChanged, this, [this] {
			// Обновляем только состав комбо паков, не трогая рабочие правки.
			const QString keep = d->currentPackId;
			d->refreshCombo(keep);
		});

		if (d->databases) {
			connect(d->databases, &DatabasesService::openDatabasesChanged, this,
				[this] { d->ensureThumbnailsLoaded(); });
			connect(d->databases, &DatabasesService::databasesChanged, this,
				[this] { d->ensureThumbnailsLoaded(); });
		}
	}

	const auto existing = d->service ? d->service->packs() : QVector<StickerPackInfo>{};
	if (!existing.isEmpty()) {
		d->loadPackFromDb(existing.first().id, false);
	}
	else {
		d->startDraft(QStringLiteral("pack_")
			+ QUuid::createUuid().toString(QUuid::WithoutBraces).left(6),
			QStringLiteral("Стикер-пак"), QString(), false);
		d->printInfo(QStringLiteral("Стандартная база стикер-паков пуста. "
			"Используйте «Новый пак» или «Добавить» и нажмите «Сохранить»."));
	}
}

StickerPackDocument::~StickerPackDocument() = default;

void StickerPackDocument::onContextAttached() {
	if (auto ctx = context()) {
		const QString wanted = ctx->variable(QStringLiteral("sticker.pack")).toString();
		if (!wanted.isEmpty() && d->service) {
			if (const auto pack = d->service->findPack(wanted)) {
				d->loadPackFromDb(pack->id, false);
				return;
			}
		}
	}
	d->updateContextLocation();
}

void StickerPackDocument::showEvent(QShowEvent* event) {
	QWidget::showEvent(event);
	d->ensureThumbnailsLoaded();
}

void StickerPackDocument::refresh() {
	if (!d->service) {
		return;
	}
	d->refreshCombo(d->currentPackId);
	if (!isModified()) {
		if (!d->currentPackId.isEmpty()) {
			d->loadPackFromDb(d->currentPackId, true);
		}
	}
	d->ensureThumbnailsLoaded();
}

bool StickerPackDocument::save() {
	if (!d->service) {
		d->printError(QStringLiteral("Сервис стикер-паков недоступен."));
		return false;
	}
	QVector<StickerInfo> list;
	list.reserve(d->items.size());
	for (const auto& item : d->items) {
		StickerInfo info;
		info.id = item.id;
		info.name = item.name;
		info.emoji = item.emoji;
		info.mediaHash = item.mediaHash;
		info.mime = item.mime;
		info.durationMs = item.durationMs;
		info.width = item.width;
		info.height = item.height;
		info.data = item.bytes;
		list.append(info);
	}

	QString error;
	QString savedId;
	if (!d->service->savePack(d->currentPackId, d->packName, d->packTitle,
		d->packDescription, list, &savedId, &error)) {
		d->printError(error);
		return false;
	}

	const QSet<QString> selected = d->selectedIds();
	d->loadPackFromDb(savedId, false);
	for (int row = 0; row < d->stickersList->count(); row++) {
		auto* item = d->stickersList->item(row);
		if (item && selected.contains(item->data(Qt::UserRole).toString())) {
			item->setSelected(true);
		}
	}
	const QString where = d->databasePath().isEmpty()
		? QStringLiteral("стандартной базе stickers") : d->databasePath();
	d->printSuccess(QStringLiteral("Пак «%1» сохранён в %2 (стикеров: %3).")
		.arg(d->packTitle, where).arg(list.size()));
	return true;
}

QWidget* StickerPackDocument::createPropertiesEditor(QWidget* parent) {
	QWidget* w = DocumentWidget::createPropertiesEditor(parent);
	auto* form = qobject_cast<QFormLayout*>(w->layout());
	if (!form) {
		return w;
	}
	auto* code = new QLineEdit(d->packName, w);
	code->setObjectName(QStringLiteral("StickerPropsCode"));
	auto* title = new QLineEdit(d->packTitle, w);
	title->setObjectName(QStringLiteral("StickerPropsTitle"));
	auto* description = new QLineEdit(d->packDescription, w);
	description->setObjectName(QStringLiteral("StickerPropsDescription"));
	form->addRow(QStringLiteral("Код пака:"), code);
	form->addRow(QStringLiteral("Название пака:"), title);
	form->addRow(QStringLiteral("Описание:"), description);

	connect(code, &QLineEdit::textEdited, this, [this](const QString& text) {
		d->packName = text.trimmed();
		d->markModified();
	});
	connect(title, &QLineEdit::textEdited, this, [this](const QString& text) {
		d->packTitle = text.trimmed();
		d->markModified();
	});
	connect(description, &QLineEdit::textEdited, this, [this](const QString& text) {
		d->packDescription = text;
		d->markModified();
	});
	return w;
}

QString StickerPackDocument::currentPackId() const {
	return d->currentPackId;
}

QString StickerPackDocument::currentDatabasePath() const {
	return d->databasePath();
}

bool StickerPackDocument::openDatabase(const QString& dbFilePath) {
	if (!d->service) {
		d->printError(QStringLiteral("Сервис стикер-паков недоступен."));
		return false;
	}
	if (!d->confirmDiscard()) {
		return false;
	}

	QString target = dbFilePath.trimmed();
	if (!target.isEmpty()) {
		target = QFileInfo(target).absoluteFilePath();
		if (!d->databases
			|| !d->databases->connection(QStringLiteral("stickers"), target)) {
			d->printError(QStringLiteral("Не удалось открыть базу стикер-паков: %1 "
				"(ожидается незашифрованная база SQLite типа stickers).").arg(target));
			return false;
		}
	}

	d->service->setDatabasePath(target);
	d->currentPackId.clear();
	const auto packsList = d->service->packs();
	if (!packsList.isEmpty()) {
		d->loadPackFromDb(packsList.first().id, false);
	}
	else {
		d->startDraft(QStringLiteral("pack_")
			+ QUuid::createUuid().toString(QUuid::WithoutBraces).left(6),
			QStringLiteral("Стикер-пак"), QString(), false);
	}
	d->updateContextLocation();
	d->printInfo(target.isEmpty()
		? QStringLiteral("Открыта стандартная база стикер-паков.")
		: QStringLiteral("Открыта база стикер-паков: %1").arg(target));
	return true;
}

bool StickerPackDocument::createNewPack(const QString& code, const QString& title,
	const QString& description) {
	if (!d->service) {
		return false;
	}
	if (!StickerPackService::isValidPackName(code.trimmed())) {
		d->printWarning(QStringLiteral("Некорректный код нового пака: нужны 1–48 символов "
			"(латиница, цифры, _), без пробелов."));
		return false;
	}
	if (!d->confirmDiscard()) {
		return false;
	}
	d->startDraft(code, title, description, true);
	d->printInfo(QStringLiteral("Подготовлен новый пак «%1». Добавьте стикеры и нажмите "
		"«Сохранить» для записи в базу.").arg(d->packTitle));
	return true;
}

void StickerPackDocument::openNewPackDialog() {
	d->openNewPackDialogAction();
}

bool StickerPackDocument::addStickerFiles(const QStringList& filePaths) {
	if (!d->service || filePaths.isEmpty()) {
		return false;
	}
	QSet<QString> addedIds;
	int added = 0;
	for (const auto& path : filePaths) {
		if (!StickerPackService::isSupportedStickerFile(path)) {
			d->printWarning(QStringLiteral("Пропущен неподдерживаемый файл: %1").arg(path));
			continue;
		}
		QFile file(path);
		if (!file.open(QIODevice::ReadOnly)) {
			d->printWarning(QStringLiteral("Не удалось прочитать файл стикера: %1").arg(path));
			continue;
		}
		const QByteArray bytes = file.readAll();
		const QString mime = mimeForStickerPath(path);
		Private::WorkingSticker created;
		const QString baseName = QFileInfo(path).completeBaseName();
		if (d->addStickerBytes(bytes, mime, baseName, QString(), &created)) {
			addedIds.insert(created.id);
			added++;
		}
	}
	if (added == 0) {
		return false;
	}
	d->rebuildListItems(&addedIds);
	d->markModified();
	d->printInfo(QStringLiteral("Добавлено стикеров в список: %1. Для записи в базу нажмите "
		"«Сохранить».").arg(added));
	return true;
}

bool StickerPackDocument::pasteFromClipboard() {
	if (!d->service) {
		return false;
	}
	const QClipboard* clipboard = QGuiApplication::clipboard();
	if (!clipboard) {
		return false;
	}
	const QMimeData* mime = clipboard->mimeData();
	if (!mime) {
		return false;
	}

	// Внутренний буфер стикеров (Cut / Ctrl+X нескольких элементов).
	if (mime->hasFormat(QString::fromLatin1(kStickerClipboardMime))) {
		const QJsonDocument doc = QJsonDocument::fromJson(
			mime->data(QString::fromLatin1(kStickerClipboardMime)));
		const QJsonArray array = doc.object()
			.value(QStringLiteral("stickers")).toArray();
		QSet<QString> addedIds;
		int count = 0;
		for (const auto& value : array) {
			const QJsonObject obj = value.toObject();
			const QByteArray bytes = QByteArray::fromBase64(
				obj.value(QStringLiteral("bytes")).toString().toLatin1());
			const QString mimeType = obj.value(QStringLiteral("mime")).toString();
			Private::WorkingSticker created;
			if (d->addStickerBytes(bytes,
				mimeType.isEmpty() ? QStringLiteral("image/png") : mimeType,
				obj.value(QStringLiteral("name")).toString(),
				obj.value(QStringLiteral("emoji")).toString(), &created)) {
				addedIds.insert(created.id);
				count++;
			}
		}
		if (count > 0) {
			d->rebuildListItems(&addedIds);
			d->markModified();
			d->printInfo(QStringLiteral("Вставлено стикеров из буфера: %1.").arg(count));
			return true;
		}
	}

	if (mime->hasImage()) {
		const QImage image = clipboard->image();
		if (!image.isNull()) {
			QByteArray bytes;
			QBuffer buffer(&bytes);
			buffer.open(QIODevice::WriteOnly);
			if (image.save(&buffer, "PNG")
				&& d->pasteBytesAsSticker(bytes, QStringLiteral("image/png"),
					QStringLiteral("sticker"))) {
				d->printInfo(QStringLiteral("Картинка из буфера добавлена в список стикеров."));
				return true;
			}
			return false;
		}
	}

	const QStringList paths = localImagePaths(mime);
	if (!paths.isEmpty()) {
		return addStickerFiles(paths);
	}

	d->printWarning(QStringLiteral("В буфере обмена нет картинки или файлов изображений."));
	return false;
}

bool StickerPackDocument::cutSelectedStickers() {
	const QSet<QString> selected = d->selectedIds();
	if (selected.isEmpty()) {
		d->printWarning(QStringLiteral("Не выбрано ни одного стикера для вырезания."));
		return false;
	}
	QJsonArray array;
	QImage firstImage;
	int count = 0;
	QVector<Private::WorkingSticker> remaining;
	remaining.reserve(d->items.size());
	for (const auto& item : d->items) {
		if (selected.contains(item.id)) {
			const QByteArray bytes = item.bytes;
			QImage image;
			image.loadFromData(bytes);
			if (count == 0 && !image.isNull()) {
				firstImage = image;
			}
			QJsonObject obj;
			obj.insert(QStringLiteral("name"), item.name);
			obj.insert(QStringLiteral("emoji"), item.emoji);
			QString mimeType = item.mime.isEmpty()
				? QMimeDatabase().mimeTypeForData(bytes).name() : item.mime;
			if (mimeType.isEmpty()) {
				mimeType = QStringLiteral("image/png");
			}
			obj.insert(QStringLiteral("mime"), mimeType);
			obj.insert(QStringLiteral("bytes"),
				QString::fromLatin1(bytes.toBase64()));
			array.append(obj);
			count++;
		}
		else {
			remaining.append(item);
		}
	}
	if (count == 0) {
		return false;
	}

	auto* mime = new QMimeData();
	QJsonObject root;
	root.insert(QStringLiteral("stickers"), array);
	mime->setData(QString::fromLatin1(kStickerClipboardMime),
		QJsonDocument(root).toJson(QJsonDocument::Compact));
	if (!firstImage.isNull()) {
		mime->setImageData(QVariant::fromValue(firstImage));
	}
	QGuiApplication::clipboard()->setMimeData(mime);

	d->items = remaining;
	d->rebuildListItems();
	d->markModified();
	d->printInfo(QStringLiteral("Вырезано стикеров: %1.").arg(count));
	return true;
}

bool StickerPackDocument::removeSelectedStickers() {
	const QSet<QString> selected = d->selectedIds();
	if (selected.isEmpty()) {
		d->printWarning(QStringLiteral("Стикеры не выбраны. Выделите стикеры мышью "
			"с Ctrl или рамкой для удаления."));
		return false;
	}
	QVector<Private::WorkingSticker> remaining;
	remaining.reserve(d->items.size());
	for (const auto& item : d->items) {
		if (!selected.contains(item.id)) {
			remaining.append(item);
		}
	}
	const int removed = d->items.size() - remaining.size();
	d->items = remaining;
	d->rebuildListItems();
	d->markModified();
	d->printInfo(QStringLiteral("Удалено стикеров из списка: %1 (применится при сохранении).")
		.arg(removed));
	return removed > 0;
}

bool StickerPackDocument::renameSticker(const QString& stickerId,
	const QString& newName) {
	if (stickerId.isEmpty()) {
		d->printWarning(QStringLiteral("Выберите стикер для переименования."));
		return false;
	}
	int targetIndex = -1;
	for (int i = 0; i < d->items.size(); i++) {
		if (d->items.at(i).id == stickerId) {
			targetIndex = i;
			break;
		}
	}
	if (targetIndex < 0) {
		d->printWarning(QStringLiteral("Стикер для переименования не найден."));
		return false;
	}
	if (newName.trimmed().isEmpty()) {
		d->printWarning(QStringLiteral("Имя стикера не должно быть пустым."));
		return false;
	}
	const QString clean = StickerPackService::sanitizeStickerName(newName.trimmed());
	for (int i = 0; i < d->items.size(); i++) {
		if (i != targetIndex
			&& d->items.at(i).name.compare(clean, Qt::CaseInsensitive) == 0) {
			d->printWarning(QStringLiteral("Стикер с именем «%1» уже есть в паке.").arg(clean));
			return false;
		}
	}

	d->items[targetIndex].name = clean;
	const QSet<QString> keepSelected{ stickerId };
	d->rebuildListItems(&keepSelected);
	d->markModified();
	d->printInfo(QStringLiteral("Стикер переименован в «%1» (применится к базе при "
		"сохранении).").arg(clean));
	return true;
}

bool StickerPackDocument::renameStickerDialog(const QString& stickerId) {
	const QString id = d->renameTargetId(stickerId);
	if (id.isEmpty()) {
		d->printWarning(QStringLiteral("Выберите стикер для переименования."));
		return false;
	}
	QString currentName;
	for (const auto& item : d->items) {
		if (item.id == id) {
			currentName = item.name;
			break;
		}
	}
	RenameStickerDialog dialog(this);
	dialog.setName(currentName);
	if (dialog.exec() != QDialog::Accepted) {
		return false;
	}
	return renameSticker(id, dialog.stickerName());
}

bool StickerPackDocument::exportToArchive(const QString& zipPath) {
	if (!d->service) {
		return false;
	}
	const QSet<QString> selected = d->selectedIds();
	QVector<StickerInfo> exportList;
	for (const auto& item : d->items) {
		if (selected.isEmpty() || selected.contains(item.id)) {
			StickerInfo info;
			info.name = item.name;
			info.emoji = item.emoji;
			info.mediaHash = item.mediaHash;
			info.mime = item.mime;
			info.durationMs = item.durationMs;
			info.width = item.width;
			info.height = item.height;
			info.data = item.bytes;
			exportList.append(info);
		}
	}
	if (exportList.isEmpty()) {
		d->printWarning(QStringLiteral("Нет стикеров для экспорта."));
		return false;
	}
	QString error;
	if (!d->service->exportStickerItems(d->packName, d->packTitle, d->packDescription,
		exportList, zipPath, &error)) {
		d->printError(error);
		return false;
	}
	d->printSuccess(QStringLiteral("Экспортировано стикеров: %1 в %2.")
		.arg(exportList.size()).arg(zipPath));
	return true;
}

bool StickerPackDocument::importFromArchive(const QString& zipPath) {
	if (!d->service || !d->confirmDiscard()) {
		return false;
	}
	QString error;
	const auto importedId = d->service->importPack(zipPath, &error);
	if (!importedId) {
		d->printError(error);
		return false;
	}
	d->loadPackFromDb(*importedId, false);
	d->printSuccess(QStringLiteral("Стикер-пак импортирован в %1.")
		.arg(d->databasePath().isEmpty()
			? QStringLiteral("стандартную базу stickers") : d->databasePath()));
	return true;
}

void StickerPackDocument::showStickerContextMenu(const QPoint& globalPos) {
	QMenu menu(this);
	const bool hasSelection = !d->selectedIds().isEmpty();
	const QClipboard* clipboard = QGuiApplication::clipboard();
	bool canPaste = clipboard && clipboard->image().isNull() == false;
	if (!canPaste && clipboard) {
		canPaste = clipboard->mimeData()->hasFormat(
			QString::fromLatin1(kStickerClipboardMime))
			|| !localImagePaths(clipboard->mimeData()).isEmpty();
	}

	QAction* paste = menu.addAction(QStringLiteral("Вставить"));
	paste->setObjectName(QStringLiteral("StickerMenuPaste"));
	paste->setShortcut(QKeySequence(QKeySequence::Paste));
	paste->setEnabled(canPaste);
	connect(paste, &QAction::triggered, this, [this] { pasteFromClipboard(); });

	QAction* pasteFiles = menu.addAction(QStringLiteral("Вставить…"));
	pasteFiles->setObjectName(QStringLiteral("StickerMenuPasteFiles"));
	connect(pasteFiles, &QAction::triggered, this, [this] {
		d->openAddFilesDialog();
	});

	QAction* rename = menu.addAction(QStringLiteral("Переименовать"));
	rename->setObjectName(QStringLiteral("StickerMenuRename"));
	rename->setEnabled(!d->renameTargetId(QString()).isEmpty());
	connect(rename, &QAction::triggered, this, [this] {
		renameStickerDialog(QString());
	});

	menu.addSeparator();
	QAction* cut = menu.addAction(QStringLiteral("Вырезать"));
	cut->setShortcut(QKeySequence(QKeySequence::Cut));
	cut->setEnabled(hasSelection);
	connect(cut, &QAction::triggered, this, [this] { cutSelectedStickers(); });

	QAction* remove = menu.addAction(QStringLiteral("Удалить"));
	remove->setShortcut(QKeySequence(QKeySequence::Delete));
	remove->setEnabled(hasSelection);
	connect(remove, &QAction::triggered, this, [this] {
		removeSelectedStickers();
	});

	menu.addSeparator();
	QAction* selectAll = menu.addAction(QStringLiteral("Выделить всё"));
	selectAll->setShortcut(QKeySequence(QKeySequence::SelectAll));
	connect(selectAll, &QAction::triggered, this, [this] {
		d->stickersList->selectAll();
	});

	menu.exec(globalPos);
}

bool StickerPackDocument::eventFilter(QObject* watched, QEvent* event) {
	if (watched == d->stickersList || watched == d->stickersList->viewport()) {
		if (event->type() == QEvent::DragEnter
			|| event->type() == QEvent::DragMove) {
			auto* drag = static_cast<QDragMoveEvent*>(event);
			if (!localImagePaths(drag->mimeData()).isEmpty()) {
				drag->acceptProposedAction();
				return true;
			}
		}
		else if (event->type() == QEvent::Drop) {
			auto* drop = static_cast<QDropEvent*>(event);
			const QStringList paths = localImagePaths(drop->mimeData());
			if (!paths.isEmpty()) {
				addStickerFiles(paths);
				drop->acceptProposedAction();
				return true;
			}
		}
	}
	return DocumentWidget::eventFilter(watched, event);
}
