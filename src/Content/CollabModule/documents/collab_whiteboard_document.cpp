#include "Content/CollabModule/documents/collab_whiteboard_document.h"
#include "Libs/Collab/board/board_crdt_state.h"
#include "Content/CollabModule/services/board_recent_files_service.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Libs/CollabNet/collab_network_service.h"
#include "Content/CollabModule/storage/board_buffer_storage.h"
#include "Content/CollabModule/storage/board_database_storage.h"
#include "Content/CollabModule/widgets/board_card_dialog.h"
#include "Content/CollabModule/widgets/collab_authority_banner.h"
#include "Content/CollabModule/widgets/collab_presence_overlay.h"
#include "Content/CollabModule/widgets/collab_whiteboard_widget.h"
#include "Content/CollabModule/services/collab_names_service.h"
#include "Content/DatabaseModule/services/databases_service.h"
#include "Libs/BaseWidgets/ribbon/document_ribbon.h"
#include "Libs/BaseWidgets/ribbon/ribbon_button.h"
#include "Libs/DocumentsUI/ui/doc_area.h"
#include "Libs/DocumentsUI/ui/doc_widget.h"
#include "Libs/DocumentsUI/ui/main_window.h"
#include "Libs/EngineAbstractions/scripting/command_context/context_buffer.h"
#include "Libs/Board/board_theme.h"
#include "Libs/Board/item/board_item.h"
#include "Libs/Board/item/board_card.h"
#include "Libs/Board/item/board_header_card.h"
#include "Libs/Board/item/board_line.h"
#include "Libs/Board/item/board_text_card.h"
#include "Libs/Board/model/board.h"
#include "Libs/Board/view/board_view.h"
#include "Libs/Collab/collab_presence.h"
#include "Libs/Net/net_types.h"
#include "Libs/Replica/crdt/crdt_strategy.h"
#include "Libs/Replica/in_memory/in_memory_stores.h"
#include "Libs/Replica/replica/replica_engine.h"
#include "Libs/EngineAbstractions/scripting/command_context.h"
#include "Libs/EngineAbstractions/scripting/command_controller.h"
#include "Libs/Resources/resources.h"

#include <QPointer>
#include <QAction>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDebug>
#include <QDialog>
#include <QDir>
#include <QEvent>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHash>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLabel>
#include <QList>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPointF>
#include <QRegularExpression>
#include <QPushButton>
#include <QRectF>
#include <QSet>
#include <QSignalBlocker>
#include <QSizeF>
#include <QStringList>
#include <QTimer>
#include <QToolButton>
#include <QUuid>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <QWidget>

namespace {

constexpr const char* kPathVariable = "path";
constexpr const char* kBoardExtension = ".db";

QString displayTitleForBuffer(const QString& name) {
	return CollabWhiteboardDocument::tr("Буфер: %1").arg(name);
}

} // namespace

namespace {

MainWindow* findMainWindow(QWidget* widget) {
	for (auto* current = widget; current; current = current->parentWidget()) {
		if (auto* window = qobject_cast<MainWindow*>(current)) {
			return window;
		}
	}
	return nullptr;
}

} // namespace

struct CollabWhiteboardDocument::Private {
	struct LoadState {
		QString title;
		qreal zoom = 1.0;
		QPointF origin;
		bool hasView = false;
	};

	struct ContentEditor {
		std::shared_ptr<CommandContext> context;
		std::shared_ptr<ContextBuffer> buffer;
		QPointer<DocumentWidget> document;
	};

	CollabWhiteboardDocument* q = nullptr;
	DatabasesService* databases = nullptr;
	BoardRecentFilesService* recentFiles = nullptr;
	QPointer<CollabHostService> collabHost;
	QString collabServiceId;
	QString collabDocumentId;
	PeerId hostPeer;

	CollabWhiteboardWidget* widget = nullptr;
	QPointer<CollabAuthorityBanner> authorityBanner;
	BoardView* view = nullptr;
	DocumentRibbon* ribbon = nullptr;
	RibbonButton* openButton = nullptr;
	RibbonButton* saveButton = nullptr;
	RibbonButton* undoButton = nullptr;
	RibbonButton* redoButton = nullptr;
	RibbonButton* deleteButton = nullptr;
	RibbonButton* copyButton = nullptr;
	RibbonButton* pasteButton = nullptr;
	RibbonButton* createButton = nullptr;
	QPointer<CollabPresenceOverlay> presenceOverlay;
	QTimer presenceSendTimer;
	QPointF lastCursorBoard;
	QPointF lastSentCursorBoard;
	QStringList lastSentSelection;
	bool cursorInside = false;
	qint64 lastPresenceSentMs = 0;
	qint64 lastViewSentMs = 0;
	QSet<QString> maskedContentItems;
	QSet<QString> maskedTitleItems;
	QMenu* openMenu = nullptr;
	QMenu* saveMenu = nullptr;

	std::unique_ptr<IBoardStorage> storage;
	QHash<QString, ContentEditor> contentEditors;
	quint64 contentGeneration = 0;
	QTimer propertiesRefreshTimer;
	QTimer boardSendTimer;
	QTimer lockRenewTimer;
	QTimer autosaveTimer;
	std::unique_ptr<ReplicaEngine> boardReplica;
	BoardCrdtState* boardCrdt = nullptr;
	QJsonObject lastBoardState;
	QSet<QString> localLockedItems;
	bool syncingLocks = false;
	bool localDirty = false;
	QRectF lastSentPresenceView;
	bool sharedBoard = false;
	QString path;
	QString bufferName;
	QString lastDirectory = QDir::currentPath();
	bool updatingPath = false;
	bool restoring = false;
	bool initialized = false;
	bool readOnly = false;
	quint64 savedRevision = 0;

	Board* board() const;
	void createRibbon();
	void loadTheme();
	void setPathVariable(const QString& value);
	bool applyBytes(const QByteArray& bytes, LoadState* state, QString* error);
	bool reloadCurrent();
	bool saveCurrent();
	void recordRecent();
	void markSaved();
	void updateEditButtons();
	void applyRights();
	void chooseOpenFile();
	void chooseSaveToBuffer();
	void showCreateCardDialog();
	void openContentDocument(BoardHeaderCard* card);
	void bindContentEditor(BoardHeaderCard* card, const QString& documentId,
		const std::shared_ptr<CommandContext>& editorContext,
		const std::shared_ptr<ContextBuffer>& buffer,
		DocumentWidget* document);
	void refreshOpenMenu();
	QByteArray serialize() const;
	QString locationDescription() const;
	bool confirmDiscard();
	void scheduleBoardSend();
	void applyRemoteBoard(const QString& serviceId, const QString& documentId);
	void syncSelectionLocks();
	void applyRemoteLocks();
	void releaseLocalLocks();
	void bindSharedStorage();
	void syncSharedTitle();
	void ensureDefaultStorage();
	void unlockOfflineBoard();
	QString boardStreamId() const;
	void initBoardReplica();
	void flushBoardOperations();
	void applyBoardOperation(const PeerId& peer, const ReplicaOp& op);
	void registerBoardDatabase(const QString& path);
	bool canItem(const QString& key, const QString& itemId = {}) const;
	bool canCreateKind(const QString& kind) const;
	bool hasCreateAnyKind() const;
	bool hasAnyEditRight() const;
	void updateMaskedSetsFromState(const QJsonObject& state);
	void setupPresence();
	void sendLocalPresenceFrame();
	void clearBoardDisplay();
	int cursorIntervalMs() const;
	std::shared_ptr<CommandContext> globalContext() const;
};

Board* CollabWhiteboardDocument::Private::board() const {
	return view ? view->board() : nullptr;
}

void CollabWhiteboardDocument::Private::scheduleBoardSend() {
	if (!boardReplica || restoring) {
		return;
	}
	if (sharedBoard && collabHost && !collabHost->isServiceWritable(collabServiceId)) {
		localDirty = false;
		return;
	}
	localDirty = true;
	boardSendTimer.start();
}

void CollabWhiteboardDocument::Private::updateMaskedSetsFromState(
	const QJsonObject& state) {
	maskedContentItems.clear();
	maskedTitleItems.clear();
	for (const auto& value : state.value(QStringLiteral("items")).toArray()) {
		const QJsonObject item = value.toObject();
		const QString id = item.value(QStringLiteral("id")).toString();
		for (const auto& flag : item.value(QStringLiteral("restricted")).toArray()) {
			const QString field = flag.toString();
			if (field == QLatin1String("content")) {
				maskedContentItems.insert(id);
			}
			else if (field == QLatin1String("title")) {
				maskedTitleItems.insert(id);
			}
		}
	}
}

std::shared_ptr<CommandContext> CollabWhiteboardDocument::Private::globalContext() const {
	auto* controller = q && q->context() ? q->context()->commandController() : nullptr;
	if (controller && controller->globalContext()) {
		return controller->globalContext();
	}
	if (collabHost && collabHost->network()) {
		return collabHost->network()->globalContext();
	}
	return nullptr;
}

int CollabWhiteboardDocument::Private::cursorIntervalMs() const {
	const auto context = globalContext();
	const int hz = context ? context->variable(
		QStringLiteral("collab.presence.cursorHz"), 12).toInt() : 12;
	return 1000 / qBound(5, hz, 30);
}

void CollabWhiteboardDocument::Private::setupPresence() {
	if (!collabHost || collabServiceId.isEmpty() || !view) {
		return;
	}
	presenceOverlay = new CollabPresenceOverlay(collabHost, collabHost->names(),
		collabServiceId, collabDocumentId, view);
	presenceOverlay->setObjectName(QStringLiteral("CollabPresenceOverlay"));
	presenceOverlay->setAttribute(Qt::WA_TransparentForMouseEvents, true);
	presenceOverlay->setGeometry(0, 0, view->width(), view->height());
	presenceOverlay->setTransform([this](const QPointF& boardPoint) {
		return view ? view->toScreen(boardPoint) : boardPoint;
	});
	if (auto context = globalContext()) {
		presenceOverlay->setShowObservers(context->variable(
			QStringLiteral("collab.presence.showObservers"), true).toBool());
		QObject::connect(context.get(), &CommandContext::variableChanged, q,
			[this](const QString&, const QString& name, const QVariant&, const QVariant& value) {
				if (!presenceOverlay) {
					return;
				}
				if (name == QLatin1String("collab.presence.showObservers")) {
					presenceOverlay->setShowObservers(value.toBool());
				}
				else if (name == QLatin1String("collab.presence.cursorHz")) {
					presenceSendTimer.setInterval(cursorIntervalMs());
				}
			});
	}
	presenceOverlay->raise();
	presenceOverlay->show();

	view->installEventFilter(q);
	QObject::connect(view, &BoardView::zoomChanged, q, [this](qreal) {
		if (presenceOverlay) {
			presenceOverlay->refresh();
			presenceOverlay->update();
		}
	});
	presenceSendTimer.setInterval(cursorIntervalMs());
	QObject::connect(&presenceSendTimer, &QTimer::timeout, q,
		[this] { sendLocalPresenceFrame(); });
	presenceSendTimer.start();
}

void CollabWhiteboardDocument::Private::sendLocalPresenceFrame() {
	if (!presenceOverlay || !view || !collabHost) {
		return;
	}
	presenceOverlay->refresh();
	if (!q->isVisible() || !view->isVisible() || !cursorInside) {
		return;
	}
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	QStringList selection;
	QRectF selectionFrame;
	for (const auto& item : view->board()->items()) {
		if (!item->selected()) {
			continue;
		}
		selection.append(item->id());
		selectionFrame = selectionFrame.isNull()
			? item->rect() : selectionFrame.united(item->rect());
	}
	const qreal threshold = 2.0 / qMax<qreal>(0.1, view->zoom());
	const bool moved = std::hypot(lastCursorBoard.x() - lastSentCursorBoard.x(),
		lastCursorBoard.y() - lastSentCursorBoard.y()) > threshold;
	const bool selectionChanged = selection != lastSentSelection;
	const bool heartbeatDue = now - lastPresenceSentMs >= 1000;
	if (!moved && !selectionChanged && !heartbeatDue) {
		return;
	}
	const bool viewDue = now - lastViewSentMs >= 1000;
	const QRectF currentView = QRectF(view->toBoard(QPointF(0, 0)),
		view->toBoard(QPointF(view->width(), view->height()))).normalized();

	CollabPresence presence;
	presence.boardCursor = lastCursorBoard;
	presence.selection = selection;
	presence.selectionFrame = selectionFrame;
	presence.view = viewDue ? currentView : lastSentPresenceView;
	presence.tool = QStringLiteral("select");
	presence.visible = true;
	QString error;
	if (collabHost->sendPresence(collabServiceId, collabDocumentId, presence, &error)) {
		lastSentCursorBoard = lastCursorBoard;
		lastSentSelection = selection;
		lastPresenceSentMs = now;
		if (viewDue) {
			lastViewSentMs = now;
			lastSentPresenceView = currentView;
		}
	}
}

void CollabWhiteboardDocument::Private::applyRemoteBoard(
	const QString& serviceId, const QString& documentId) {
	if (serviceId != collabServiceId || documentId != collabDocumentId
		|| !collabHost || !view) {
		return;
	}
	if (view->isInteracting() || localDirty) {
		QTimer::singleShot(80, q, [this, serviceId, documentId] {
			applyRemoteBoard(serviceId, documentId);
		});
		return;
	}
	const QJsonObject remote = collabHost->boardState(serviceId, documentId);
	if (remote.isEmpty() || remote == view->board()->toJson()) {
		applyRemoteLocks();
		return;
	}
	restoring = true;
	QString error;
	const bool applied = view->board()->fromJson(remote, &error);
	if (!applied) {
		qWarning() << "CollabWhiteboardDocument: не удалось применить доску:"
			<< error;
	}
	if (applied && boardCrdt) {
		boardCrdt->restore(remote, nullptr);
	}
	// Снимок, который не разобрался, нельзя запоминать как текущее
	// состояние: иначе доска замирает на старом содержимом и больше не
	// публикует свои правки, хотя операции по сети продолжают приходить.
	if (applied) {
		lastBoardState = view->board()->toJson();
		updateMaskedSetsFromState(remote);
	}
	restoring = false;
	applyRemoteLocks();
	updateEditButtons();
}

void CollabWhiteboardDocument::Private::syncSelectionLocks() {
	if (syncingLocks || !collabHost || collabServiceId.isEmpty() || !view) {
		return;
	}
	syncingLocks = true;
	bool locksDirty = false;
	QSet<QString> selected;
	for (const auto& item : view->board()->items()) {
		if (item->selected() && item->kind() != BoardItem::Kind::Line) {
			selected.insert(item->id());
		}
	}
	for (auto it = localLockedItems.begin(); it != localLockedItems.end();) {
		if (!selected.contains(*it)) {
			collabHost->releaseLock(collabServiceId, collabDocumentId, *it,
				nullptr);
			// Свою аренду только что отпустили: чужого захвата на элементе
			// быть не может, поэтому снимаем возможный устаревший флаг.
			if (BoardItem* released = view->board()->itemById(*it)) {
				if (released->remoteLocked()) {
					released->setRemoteLocked(false);
					locksDirty = true;
				}
			}
			it = localLockedItems.erase(it);
		}
		else {
			it++;
		}
	}
	for (const auto& item : view->board()->items()) {
		if (!selected.contains(item->id())
			|| localLockedItems.contains(item->id())) {
			continue;
		}
		if (!readOnly) {
			const bool canLockItem = canItem(QStringLiteral("board.card.move"), item->id())
				|| canItem(QStringLiteral("board.card.resize"), item->id())
				|| canItem(QStringLiteral("board.card.content.edit"), item->id())
				|| canItem(QStringLiteral("board.card.title.edit"), item->id());
			if (!canLockItem) {
				continue;
			}
		}
		else {
			continue;
		}
		if (collabHost->isLockHeldByOther(collabServiceId, collabDocumentId,
			item->id())) {
			item->setRemoteLocked(true);
			item->setSelected(false);
			locksDirty = true;
			continue;
		}
		QString error;
		if (!collabHost->acquireLock(collabServiceId, collabDocumentId,
			item->id(), &error)) {
			qWarning() << "CollabWhiteboardDocument: элемент занят:" << error;
			item->setRemoteLocked(true);
			item->setSelected(false);
			locksDirty = true;
			continue;
		}
		localLockedItems.insert(item->id());
	}
	if (locksDirty) {
		// Сеттеры блокировок не зовут колбэки модели, поэтому перерисовку
		// (серую рамку чужого захвата) запрашиваем явно.
		view->update();
	}
	syncingLocks = false;
}

void CollabWhiteboardDocument::Private::applyRemoteLocks() {
	if (!collabHost || !view) {
		return;
	}
	if (collabServiceId.isEmpty()) {
		unlockOfflineBoard();
		return;
	}
	bool locksDirty = false;
	for (const auto& item : view->board()->items()) {
		if (item->kind() == BoardItem::Kind::Line) {
			continue;
		}
		const bool other = collabHost->isLockHeldByOther(collabServiceId,
			collabDocumentId, item->id());
		if (item->remoteLocked() != other) {
			item->setRemoteLocked(other);
			locksDirty = true;
		}
		if (other && item->selected()) {
			item->setSelected(false);
			locksDirty = true;
		}
	}
	if (locksDirty) {
		view->update();
	}
}

void CollabWhiteboardDocument::Private::releaseLocalLocks() {
	if (!collabHost) {
		return;
	}
	for (const auto& itemId : localLockedItems) {
		collabHost->releaseLock(collabServiceId, collabDocumentId, itemId,
			nullptr);
	}
	localLockedItems.clear();
}

void CollabWhiteboardDocument::Private::bindSharedStorage() {
	if (!collabHost || collabServiceId.isEmpty() || !databases) {
		return;
	}
	if (!collabHost->isServiceHostedLocally(collabServiceId)) {
		// storageRef сервиса принадлежит владельцу: гость работает по серверным
		// снимкам и не открывает, не перезаписывает этот файл/буфер.
		storage.reset();
		path.clear();
		return;
	}
	const auto descriptor = collabHost->service(collabServiceId);
	if (!descriptor || descriptor->document.storageRef.isEmpty()) {
		return;
	}
	const auto& document = descriptor->document;
	std::unique_ptr<IBoardStorage> candidate;
	QString storageRef = document.storageRef;
	if (document.storageKind == QStringLiteral("file")
		&& QFileInfo(storageRef).isRelative()) {
		QString base;
		if (auto* controller = q->context()
			? q->context()->commandController() : nullptr) {
			if (auto* resources = controller->resources()) {
				if (const auto directory = resources->Directories.get(
					QStringLiteral("path.databases"))) {
					base = directory->absolutePath();
				}
			}
		}
		if (!base.isEmpty()) {
			storageRef = QDir(base).filePath(storageRef);
		}
	}
	if (document.storageKind == QStringLiteral("buffer") && q->context()) {
		candidate = std::make_unique<BoardBufferStorage>(q->context(),
			document.storageRef);
	}
	else {
		candidate = std::make_unique<BoardDatabaseStorage>(databases,
			storageRef);
	}
	QString error;
	const auto bytes = candidate->load(&error);
	if (bytes && !bytes->isEmpty()) {
		const QJsonObject fileState = QJsonDocument::fromJson(*bytes).object();
		const quint64 fileRevision = static_cast<quint64>(
			fileState.value(QStringLiteral("revision")).toInteger());
		const quint64 hostRevision = collabHost->boardStateRevision(
			collabServiceId, collabDocumentId);
		if (collabHost->boardState(collabServiceId, collabDocumentId).isEmpty()
			|| fileRevision > hostRevision) {
			LoadState state;
			if (applyBytes(*bytes, &state, &error)) {
				storage = std::move(candidate);
				if (state.hasView && view) {
					view->setViewState(state.zoom, state.origin);
				}
			}
			else {
				qWarning() << "CollabWhiteboardDocument: не удалось загрузить "
					"общую доску:" << error;
			}
		}
		else {
			storage = std::move(candidate);
		}
	}
	else {
		storage = std::move(candidate);
	}
	path = storageRef;
	bufferName.clear();
	setPathVariable(path);
	if (storage) {
		markSaved();
		registerBoardDatabase(path);
	}
	syncSharedTitle();
}

void CollabWhiteboardDocument::Private::syncSharedTitle() {
	if (!q || !collabHost || collabServiceId.isEmpty()) {
		return;
	}
	const auto descriptor = collabHost->sharedServiceDescriptor(
		collabServiceId, hostPeer);
	if (!descriptor || descriptor->name.trimmed().isEmpty()) {
		return;
	}
	const QString name = descriptor->name.trimmed();
	if (q->title() != name) {
		q->setTitle(name);
	}
	if (auto documentContext = q->context(); documentContext
		&& documentContext->variable(QStringLiteral("location")).toString() != name) {
		documentContext->setVariable(QStringLiteral("location"), name);
	}
}

void CollabWhiteboardDocument::Private::registerBoardDatabase(
	const QString& boardPath) {
	if (!databases || boardPath.isEmpty()) {
		return;
	}
	const QFileInfo info(boardPath);
	const QString absolute = info.absoluteFilePath();
	const auto existing = databases->databases(QStringLiteral("board"));
	for (const auto& entry : existing) {
		if (QFileInfo(entry.resolvedPath).absoluteFilePath() == absolute) {
			return;
		}
	}
	QString name = info.completeBaseName();
	name.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_.-]")),
		QStringLiteral("_"));
	if (name.isEmpty()) {
		name = QStringLiteral("board");
	}
	for (const auto& entry : databases->databases()) {
		if (entry.name == name) {
			name += QStringLiteral("-") + QUuid::createUuid().toString(
				QUuid::WithoutBraces).left(8);
			break;
		}
	}
	QString error;
	if (!databases->createDatabase(name, QStringLiteral("board"), absolute,
		&error)) {
		qWarning() << "CollabWhiteboardDocument: cannot register board database"
			<< absolute << error;
	}
}

void CollabWhiteboardDocument::Private::ensureDefaultStorage() {
	if (sharedBoard || storage || !databases || !q->context()) {
		return;
	}
	QString base = q->context()->variable(
		QStringLiteral("path.databases")).toString();
	if (base.isEmpty()) {
		if (auto* controller = q->context()->commandController()) {
			if (auto* resources = controller->resources()) {
				const auto directory = resources->Directories.get(
					QStringLiteral("path.databases"));
				if (directory) {
					base = directory->absolutePath();
				}
			}
		}
	}
	if (base.isEmpty()) {
		base = QDir(QStandardPaths::writableLocation(
			QStandardPaths::AppLocalDataLocation)).filePath(
				QStringLiteral("data"));
	}
	QDir directory(QDir(base).filePath(QStringLiteral("boards")));
	if (!directory.exists() && !directory.mkpath(QStringLiteral("."))) {
		return;
	}
	path = directory.filePath(QStringLiteral("board-%1.db")
		.arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
	storage = std::make_unique<BoardDatabaseStorage>(databases, path);
	registerBoardDatabase(path);
	setPathVariable(path);
	q->setTitle(QFileInfo(path).fileName());
	if (!collabServiceId.isEmpty()) {
		syncSharedTitle();
	}
	autosaveTimer.start();
}

void CollabWhiteboardDocument::Private::unlockOfflineBoard() {
	if (sharedBoard || !view) {
		return;
	}
	for (const auto& item : view->board()->items()) {
		item->setLocked(false);
		item->setRemoteLocked(false);
	}
}

QString CollabWhiteboardDocument::Private::boardStreamId() const {
	if (!collabServiceId.isEmpty()) {
		// У сервиса одна доска: идентификатор документа может быть пустым
		// у одной из сторон, поэтому поток привязан только к сервису.
		return QStringLiteral("board:%1").arg(collabServiceId);
	}
	if (!path.isEmpty()) {
		return QStringLiteral("board:%1").arg(path);
	}
	return QStringLiteral("board:local");
}

void CollabWhiteboardDocument::Private::initBoardReplica() {
	boardReplica.reset();
	boardCrdt = nullptr;
	if (!view) {
		return;
	}
	auto state = std::make_unique<BoardCrdtState>(view->board()->toJson());
	boardCrdt = state.get();
	boardReplica = std::make_unique<ReplicaEngine>(boardStreamId(),
		QStringLiteral("board"), std::make_unique<InMemoryOperationStore>(),
		std::make_unique<InMemorySnapshotStore>(),
		std::make_unique<CrdtStrategy>(std::move(state)), true);
	lastBoardState = view->board()->toJson();
	if (collabHost && !collabServiceId.isEmpty()) {
		collabHost->storeBoardSnapshot(collabServiceId, collabDocumentId,
			lastBoardState, nullptr);
	}
}

void CollabWhiteboardDocument::Private::flushBoardOperations() {
	if (!boardReplica || !boardCrdt || !view || restoring) {
		return;
	}
	Board* target = view->board();
	const QJsonObject current = target->toJson();
	if (current == lastBoardState) {
		localDirty = false;
		return;
	}
	const QJsonArray oldItems = lastBoardState.value(
		QStringLiteral("items")).toArray();
	const bool canPublishView = !sharedBoard || !collabHost
		|| collabHost->can(collabServiceId, QStringLiteral("board.view"));
	if (!canPublishView) {
		localDirty = false;
		return;
	}
	const QJsonArray newItems = current.value(QStringLiteral("items")).toArray();
	QHash<QString, QJsonObject> oldById;
	for (const auto& value : oldItems) {
		const QJsonObject item = value.toObject();
		oldById.insert(item.value(QStringLiteral("id")).toString(), item);
	}
	QHash<QString, QJsonObject> newById;
	QJsonArray orderIds;
	for (const auto& value : newItems) {
		const QJsonObject item = value.toObject();
		const QString itemId = item.value(QStringLiteral("id")).toString();
		newById.insert(itemId, item);
		if (!maskedContentItems.contains(itemId)) {
			orderIds.append(itemId);
		}
	}
	QJsonArray oldOrderIds;
	for (const auto& value : oldItems) {
		oldOrderIds.append(value.toObject().value(QStringLiteral("id")));
	}

	auto append = [this](const QString& type, const QJsonObject& payload) {
		ReplicaOp op;
		op.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
		op.streamId = boardStreamId();
		op.actor = QStringLiteral("board");
		op.actorSeq = 0;
		op.clock = QDateTime::currentMSecsSinceEpoch();
		op.type = type;
		op.payload = payload;
		op.createdAtMs = QDateTime::currentMSecsSinceEpoch();
		QString error;
		if (!boardReplica->appendLocal(op, &error)) {
			qWarning() << "CollabWhiteboardDocument: операция доски не применена:"
				<< error;
			return;
		}
		if (collabHost && !collabServiceId.isEmpty()) {
			QString sendError;
			if (!collabHost->broadcastReplicaOperation(collabServiceId, op, {},
				&sendError)) {
				qWarning() << "CollabWhiteboardDocument: операция не отправлена:"
					<< sendError;
			}
		}
	};

	QSet<QString> handled;
	for (auto it = newById.constBegin(); it != newById.constEnd(); it++) {
		const QString id = it.key();
		handled.insert(id);
		if (!oldById.contains(id)) {
			append(QStringLiteral("add"), { { QStringLiteral("id"), id },
				{ QStringLiteral("item"), it.value() } });
			continue;
		}
		const QJsonObject previous = oldById.value(id);
		if (maskedContentItems.contains(id) || maskedTitleItems.contains(id)) {
			// Карточка с маской чтения: никогда не перезаписываем её на сервере
			// полным add с пустыми полями, передаём только геометрию move.
			const QJsonObject oldRect = previous.value(QStringLiteral("rect")).toObject();
			const QJsonObject newRect = it.value().value(QStringLiteral("rect")).toObject();
			if (oldRect != newRect && !newRect.isEmpty()) {
				append(QStringLiteral("move"), { { QStringLiteral("id"), id },
					{ QStringLiteral("rect"), newRect } });
			}
			continue;
		}
		if (previous == it.value()) {
			continue;
		}
		const QJsonObject oldRect = previous.value(
			QStringLiteral("rect")).toObject();
		const QJsonObject newRect = it.value().value(
			QStringLiteral("rect")).toObject();
		if (!oldRect.isEmpty() && !newRect.isEmpty() && oldRect != newRect) {
			append(QStringLiteral("move"), { { QStringLiteral("id"), id },
				{ QStringLiteral("rect"), newRect } });
		}
		else {
			append(QStringLiteral("add"), { { QStringLiteral("id"), id },
				{ QStringLiteral("item"), it.value() } });
		}
	}
	for (auto it = oldById.constBegin(); it != oldById.constEnd(); it++) {
		if (!handled.contains(it.key())) {
			append(QStringLiteral("remove"),
				{ { QStringLiteral("id"), it.key() } });
		}
	}

	// Порядок элементов — это z-порядок доски, и по id он не виден: у каждого
	// элемента сравнение выше ничего не замечает. Поэтому перестановка
	// дополнительно уходит операцией order со списком id в новом порядке.
	// Только чистая перестановка: при add/remove набор уже передан этими
	// операциями, а лишний полный список задел бы элементы, добавленные
	// одновременно на другой стороне.
	if (orderIds.size() == oldOrderIds.size() && orderIds != oldOrderIds) {
		append(QStringLiteral("order"),
			{ { QStringLiteral("ids"), orderIds } });
	}

	const QJsonArray oldConnections = lastBoardState.value(
		QStringLiteral("connections")).toArray();
	const QJsonArray newConnections = current.value(
		QStringLiteral("connections")).toArray();
	QHash<QString, QJsonObject> oldConnectionsById;
	for (const auto& value : oldConnections) {
		const QJsonObject connection = value.toObject();
		oldConnectionsById.insert(
			connection.value(QStringLiteral("id")).toString(), connection);
	}
	QSet<QString> newConnectionIds;
	for (const auto& value : newConnections) {
		const QJsonObject connection = value.toObject();
		const QString id = connection.value(QStringLiteral("id")).toString();
		newConnectionIds.insert(id);
		if (oldConnectionsById.value(id) != connection) {
			append(QStringLiteral("connection-add"),
				{ { QStringLiteral("id"), id },
					{ QStringLiteral("connection"), connection } });
		}
	}
	for (auto it = oldConnectionsById.constBegin();
		it != oldConnectionsById.constEnd(); it++) {
		if (!newConnectionIds.contains(it.key())) {
			append(QStringLiteral("connection-remove"),
				{ { QStringLiteral("id"), it.key() } });
		}
	}

	lastBoardState = current;
	localDirty = false;
	if (collabHost && !collabServiceId.isEmpty()) {
		collabHost->storeBoardSnapshot(collabServiceId, collabDocumentId,
			current, nullptr);
	}
}

void CollabWhiteboardDocument::Private::applyBoardOperation(const PeerId& peer,
	const ReplicaOp& op) {
	if (!boardReplica || !boardCrdt) {
		return;
	}
	if (op.streamId != boardStreamId()
		&& (collabServiceId.isEmpty()
			|| !op.streamId.contains(collabServiceId))) {
		return;
	}
	QString error;
	if (!boardReplica->receive(op, &error)) {
		qWarning() << "CollabWhiteboardDocument: операция доски отклонена:"
			<< error;
		return;
	}
	// Ретрансляцию на других гостей с проекцией прав выполняет CollabHostService
	// до эмита replicaOperationReceived — здесь повторно не отправляем.
	restoring = true;
	if (view->board()->fromJson(boardCrdt->snapshot(), &error)) {
		lastBoardState = view->board()->toJson();
		updateMaskedSetsFromState(boardCrdt->snapshot());
	}
	else {
		// Неудачный снимок оставляет доску на прежнем состоянии. Запоминать
		// его как текущее нельзя: следующая правка даст дифф относительно
		// никогда не применённого состояния.
		qWarning() << "CollabWhiteboardDocument: состояние операции не применено:"
			<< error;
	}
	restoring = false;
	if (collabHost && !collabServiceId.isEmpty()) {
		collabHost->storeBoardSnapshot(collabServiceId, collabDocumentId,
			lastBoardState, nullptr);
	}
	updateEditButtons();
}

bool CollabWhiteboardDocument::Private::applyBytes(const QByteArray& bytes,
	LoadState* state, QString* error) {
	Board* target = board();
	if (!target) {
		if (error) {
			*error = CollabWhiteboardDocument::tr("Доска недоступна");
		}
		return false;
	}
	contentEditors.clear();
	contentGeneration++;
	if (state) {
		*state = LoadState();
	}

	if (bytes.trimmed().isEmpty()) {
		restoring = true;
		target->clear();
		target->clearUndoStack();
		restoring = false;
		return true;
	}

	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(bytes, &parseError);
	if (document.isNull() || !document.isObject()) {
		if (error) {
			*error = CollabWhiteboardDocument::tr("Некорректный JSON доски: %1")
				.arg(parseError.errorString());
		}
		return false;
	}

	const QJsonObject root = document.object();
	const QJsonObject boardJson = root.value(QStringLiteral("board")).isObject()
		? root.value(QStringLiteral("board")).toObject() : root;

	restoring = true;
	const bool restored = target->fromJson(boardJson, error);
	restoring = false;
	if (!restored) {
		return false;
	}

	if (state) {
		state->title = root.value(QStringLiteral("title")).toString();
		const QJsonObject viewState = root.value(QStringLiteral("view")).toObject();
		if (!viewState.isEmpty()) {
			state->hasView = true;
			state->zoom = viewState.value(QStringLiteral("zoom")).toDouble(1.0);
			state->origin = QPointF(
				viewState.value(QStringLiteral("originX")).toDouble(),
				viewState.value(QStringLiteral("originY")).toDouble());
		}
	}
	return true;
}

bool CollabWhiteboardDocument::Private::reloadCurrent() {
	if (!storage) {
		return false;
	}
	QString error;
	const auto bytes = storage->load(&error);
	if (!bytes.has_value()) {
		QMessageBox::warning(q, CollabWhiteboardDocument::tr("Открыть доску"), error);
		return false;
	}
	LoadState state;
	if (!applyBytes(*bytes, &state, &error)) {
		QMessageBox::warning(q, CollabWhiteboardDocument::tr("Открыть доску"), error);
		return false;
	}
	if (!state.title.isEmpty()) {
		q->setTitle(state.title);
	}
	if (!collabServiceId.isEmpty()) {
		syncSharedTitle();
	}
	if (state.hasView && view) {
		view->setViewState(state.zoom, state.origin);
	}
	markSaved();
	emit q->propertiesChanged();
	return true;
}

QByteArray CollabWhiteboardDocument::Private::serialize() const {
	const Board* target = board();
	if (!target || !view) {
		return {};
	}
	QJsonObject root = target->toJson();
	root.insert(QStringLiteral("title"), q->title());
	QJsonObject viewState;
	viewState.insert(QStringLiteral("zoom"), view->zoom());
	viewState.insert(QStringLiteral("originX"), view->viewOrigin().x());
	viewState.insert(QStringLiteral("originY"), view->viewOrigin().y());
	root.insert(QStringLiteral("view"), viewState);
	return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

bool CollabWhiteboardDocument::Private::saveCurrent() {
	if (!storage) {
		return false;
	}
	if (sharedBoard && (!collabHost || !collabHost->isServiceHostedLocally(collabServiceId))) {
		return false;
	}
	QString error;
	if (!storage->save(serialize(), &error)) {
		QMessageBox::warning(q, CollabWhiteboardDocument::tr("Сохранить доску"), error);
		return false;
	}
	if (storage->kind() == QLatin1String("database")) {
		recordRecent();
	}
	markSaved();
	emit q->propertiesChanged();
	if (auto context = q->context()) {
		context->fireEvent(CommandContext::documentSaveCompleteEvent());
	}
	return true;
}

void CollabWhiteboardDocument::Private::recordRecent() {
	if (!recentFiles || !storage
		|| storage->kind() != QLatin1String("database")) {
		return;
	}
	QString error;
	if (!recentFiles->record(path, q->title(), &error)) {
		qWarning() << "CollabWhiteboardDocument: cannot record recent board" << path << error;
	}
}

void CollabWhiteboardDocument::Private::markSaved() {
	Board* target = board();
	savedRevision = target ? target->revision() : 0;
	q->setModified(false);
	updateEditButtons();
}

bool CollabWhiteboardDocument::Private::canItem(const QString& key,
	const QString& itemId) const {
	if (!collabHost || collabServiceId.isEmpty()) {
		return false;
	}
	return collabHost->canBoardCard(collabServiceId, collabDocumentId, itemId, key);
}

bool CollabWhiteboardDocument::Private::canCreateKind(const QString& kind) const {
	if (!collabHost || collabServiceId.isEmpty()) {
		return false;
	}
	const auto rights = collabHost->effectiveRights(collabServiceId);
	return rights && rights->value(QStringLiteral("board.card.create"))
		.toStringList().contains(kind);
}

bool CollabWhiteboardDocument::Private::hasCreateAnyKind() const {
	if (!collabHost || collabServiceId.isEmpty()) {
		return true;
	}
	const auto rights = collabHost->effectiveRights(collabServiceId);
	return rights && !rights->value(QStringLiteral("board.card.create"))
		.toStringList().isEmpty();
}

bool CollabWhiteboardDocument::Private::hasAnyEditRight() const {
	if (!collabHost || collabServiceId.isEmpty()) {
		return true;
	}
	const QStringList editKeys = {
		QStringLiteral("board.card.move"), QStringLiteral("board.card.resize"),
		QStringLiteral("board.card.content.edit"), QStringLiteral("board.card.title.edit"),
		QStringLiteral("board.card.delete"), QStringLiteral("board.connection.edit"),
		QStringLiteral("board.line.edit") };
	for (const QString& key : editKeys) {
		if (canItem(key)) {
			return true;
		}
	}
	if (hasCreateAnyKind()) {
		return true;
	}
	const auto rights = collabHost->effectiveRights(collabServiceId);
	if (rights) {
		for (auto item = rights->items.constBegin(); item != rights->items.constEnd(); ++item) {
			for (auto value = item.value().constBegin(); value != item.value().constEnd(); ++value) {
				if (value.key().startsWith(QStringLiteral("board."))
					&& value.key() != QLatin1String("board.view")
					&& value.key() != QLatin1String("board.card.content.read")
					&& value.key() != QLatin1String("board.card.title.read")
					&& value.value().isValid() && value.value().toBool()) {
					return true;
				}
			}
		}
	}
	return false;
}

void CollabWhiteboardDocument::Private::updateEditButtons() {
	Board* target = board();
	const bool selected = target && target->selectedCount() > 0;
	const bool connectionSelected = target
		&& !target->selectedConnectionId().isEmpty();
	bool canDelete = false;
	if (target && !readOnly) {
		if (connectionSelected && canItem(QStringLiteral("board.connection.edit"))) {
			canDelete = true;
		}
		for (const auto* item : target->selectedItems()) {
			if (canItem(QStringLiteral("board.card.delete"), item->id())) {
				canDelete = true;
				break;
			}
		}
	}
	const auto setEnabled = [](RibbonButton* button, bool enabled) {
		if (button && button->mainButton()) {
			button->mainButton()->setEnabled(enabled);
		}
	};
	setEnabled(undoButton, !readOnly && !sharedBoard && target && target->canUndo());
	setEnabled(redoButton, !readOnly && !sharedBoard && target && target->canRedo());
	setEnabled(deleteButton, canDelete);
	setEnabled(copyButton, selected);
	setEnabled(pasteButton, !readOnly && hasCreateAnyKind() && target && target->canPaste());
	setEnabled(createButton, !readOnly && (!sharedBoard || hasCreateAnyKind()));
}

void CollabWhiteboardDocument::Private::applyRights() {
	if (!view) {
		return;
	}
	if (!collabHost || collabServiceId.isEmpty()) {
		readOnly = false;
		view->setReadOnly(false);
		view->setItemEditPredicate({});
		view->setAttribute(Qt::WA_TransparentForMouseEvents, false);
		view->setFocusPolicy(Qt::StrongFocus);
		unlockOfflineBoard();
		updateEditButtons();
		return;
	}
	readOnly = !hasAnyEditRight() || (sharedBoard && collabHost
		&& !collabHost->isServiceWritable(collabServiceId));
	if (readOnly && !localLockedItems.isEmpty()) {
		const auto held = localLockedItems;
		for (const QString& itemId : held) {
			collabHost->releaseLock(collabServiceId, collabDocumentId, itemId, nullptr);
		}
		localLockedItems.clear();
	}
	view->setAttribute(Qt::WA_TransparentForMouseEvents, false);
	view->setFocusPolicy(Qt::StrongFocus);
	view->setReadOnly(readOnly);
	if (sharedBoard) {
		view->setItemEditPredicate([this](const QString& action, const QString& itemId) {
			if (action == QLatin1String("move")) {
				return canItem(QStringLiteral("board.card.move"), itemId);
			}
			if (action == QLatin1String("resize")) {
				return canItem(QStringLiteral("board.card.resize"), itemId);
			}
			if (action == QLatin1String("title")) {
				return canItem(QStringLiteral("board.card.title.edit"), itemId);
			}
			if (action == QLatin1String("content")) {
				return canItem(QStringLiteral("board.card.content.edit"), itemId);
			}
			if (action == QLatin1String("delete")) {
				return canItem(QStringLiteral("board.card.delete"), itemId);
			}
			if (action == QLatin1String("order")) {
				return canItem(QStringLiteral("board.card.move"), itemId);
			}
			if (action == QLatin1String("connection")) {
				return canItem(QStringLiteral("board.connection.edit"), itemId)
					|| canItem(QStringLiteral("board.line.edit"), itemId);
			}
			if (action == QLatin1String("create")) {
				return hasCreateAnyKind();
			}
			return !readOnly;
		});
	}
	view->setToolTip(readOnly
		? CollabWhiteboardDocument::tr(
			"Доска доступна только для просмотра: панорама и зум работают, правка запрещена.")
		: QString());
	if (!collabHost->can(collabServiceId, QStringLiteral("board.view"))) {
		clearBoardDisplay();
	}
	updateEditButtons();
}

void CollabWhiteboardDocument::Private::clearBoardDisplay() {
	if (!board()) {
		return;
	}
	restoring = true;
	board()->clear();
	lastBoardState = QJsonObject();
	maskedContentItems.clear();
	maskedTitleItems.clear();
	restoring = false;
	localDirty = false;
	boardSendTimer.stop();
}

void CollabWhiteboardDocument::Private::setPathVariable(const QString& value) {
	updatingPath = true;
	q->setVariable(QString::fromLatin1(kPathVariable), value);
	if (collabServiceId.isEmpty()) {
		q->setVariable(QStringLiteral("location"), value);
	}
	updatingPath = false;
}

QString CollabWhiteboardDocument::Private::locationDescription() const {
	if (!bufferName.isEmpty()) {
		return displayTitleForBuffer(bufferName);
	}
	if (!path.isEmpty()) {
		return QDir::toNativeSeparators(path);
	}
	return CollabWhiteboardDocument::tr("Без имени");
}

void CollabWhiteboardDocument::Private::loadTheme() {
	BoardTheme theme;
	if (auto* controller = q->context() ? q->context()->commandController() : nullptr) {
		if (auto* resources = controller->resources()) {
			const auto themeDir = resources->Directories.get(QStringLiteral("path.theme"));
			if (themeDir) {
				theme = BoardTheme::loadFromThemeDirectory(themeDir->absolutePath());
				// Профиль мог быть создан до появления board.yaml: берём
				// одноимённую тему из эталонной конфигурации, не подменяя
				// пользовательскую настройку.
				const QString themeFile = themeDir->filePath(QStringLiteral("board.yaml"));
				if (!QFileInfo::exists(themeFile)) {
					if (const auto configs = resources->Directories.get(
						QStringLiteral("path.configurations"))) {
						const QString fallback = configs->filePath(
							QStringLiteral("assets/themes/%1")
								.arg(QFileInfo(themeDir->absolutePath()).fileName()));
						if (QFileInfo::exists(
							QDir(fallback).filePath(QStringLiteral("board.yaml")))) {
							theme = BoardTheme::loadFromThemeDirectory(fallback);
						}
					}
				}
			}
		}
	}
	if (view) {
		view->setTheme(theme);
	}
}

bool CollabWhiteboardDocument::Private::confirmDiscard() {
	if (sharedBoard) {
		return true;
	}
	if (!q->isModified()) {
		return true;
	}
	const auto answer = QMessageBox::question(q,
		CollabWhiteboardDocument::tr("Несохранённые изменения"),
		CollabWhiteboardDocument::tr("Сохранить изменения в «%1»?").arg(q->title()),
		QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
		QMessageBox::Save);
	if (answer == QMessageBox::Cancel) {
		return false;
	}
	if (answer == QMessageBox::Save) {
		return q->save();
	}
	return true;
}

void CollabWhiteboardDocument::Private::createRibbon() {
	ribbon = new DocumentRibbon(q);
	ribbon->setObjectName(QStringLiteral("BoardRibbon"));

	auto* fileGroup = ribbon->addGroup(CollabWhiteboardDocument::tr("Файл"));
	auto* newButton = ribbon->addButton(fileGroup, QStringLiteral("🗋"),
		CollabWhiteboardDocument::tr("Новая доска"));
	newButton->setObjectName(QStringLiteral("BoardNewButton"));
	QObject::connect(newButton, &RibbonButton::clicked, q, [this] {
		if (confirmDiscard()) {
			q->newBoard();
		}
	});

	openButton = ribbon->addButton(fileGroup, QStringLiteral("📂"),
		CollabWhiteboardDocument::tr("Открыть файл базы доски или буфер"));
	openButton->setObjectName(QStringLiteral("BoardOpenButton"));
	QObject::connect(openButton, &RibbonButton::clicked, q, [this] {
		chooseOpenFile();
	});
	openMenu = new QMenu(openButton);
	openMenu->setObjectName(QStringLiteral("BoardOpenMenu"));
	QObject::connect(openMenu, &QMenu::aboutToShow, q, [this] {
		refreshOpenMenu();
	});
	openButton->mainButton()->setMenu(openMenu);
	openButton->mainButton()->setPopupMode(QToolButton::MenuButtonPopup);

	auto* reloadButton = ribbon->addButton(fileGroup, QStringLiteral("⟳"),
		CollabWhiteboardDocument::tr("Открыть заново: перечитать текущую базу или буфер"));
	reloadButton->setObjectName(QStringLiteral("BoardReloadButton"));
	QObject::connect(reloadButton, &RibbonButton::clicked, q, [this] {
		if (confirmDiscard()) {
			reloadCurrent();
		}
	});

	saveButton = ribbon->addButton(fileGroup, QStringLiteral("💾"),
		CollabWhiteboardDocument::tr("Сохранить доску"));
	saveButton->setObjectName(QStringLiteral("BoardSaveButton"));
	QObject::connect(saveButton, &RibbonButton::clicked, q, [this] {
		q->save();
	});
	saveMenu = new QMenu(saveButton);
	saveMenu->setObjectName(QStringLiteral("BoardSaveMenu"));
	auto* saveAsAction = saveMenu->addAction(
		CollabWhiteboardDocument::tr("Сохранить в файл…"));
	saveAsAction->setObjectName(QStringLiteral("BoardSaveAsAction"));
	QObject::connect(saveAsAction, &QAction::triggered, q, [this] {
		q->saveAs();
	});
	auto* saveBufferAction = saveMenu->addAction(
		CollabWhiteboardDocument::tr("Сохранить в буфер…"));
	saveBufferAction->setObjectName(QStringLiteral("BoardSaveBufferAction"));
	QObject::connect(saveBufferAction, &QAction::triggered, q, [this] {
		chooseSaveToBuffer();
	});
	saveButton->mainButton()->setMenu(saveMenu);
	saveButton->mainButton()->setPopupMode(QToolButton::MenuButtonPopup);
	if (sharedBoard) {
		const QString reason = CollabWhiteboardDocument::tr(
			"Для общей доски файл задаётся сервисом. "
			"Сохранение выполняется автоматически.");
		newButton->setEnabled(false);
		openButton->setEnabled(false);
		reloadButton->setEnabled(false);
		saveButton->setEnabled(false);
		openButton->setToolTip(reason);
		saveButton->setToolTip(reason);
		openMenu->setEnabled(false);
		saveMenu->setEnabled(false);
	}

	auto* cardsGroup = ribbon->addGroup(CollabWhiteboardDocument::tr("Карточки"));
	createButton = ribbon->addButton(cardsGroup, QStringLiteral("➕"),
		CollabWhiteboardDocument::tr("Создать карточку или линию"));
	createButton->setObjectName(QStringLiteral("BoardCreateCardButton"));
	QObject::connect(createButton, &RibbonButton::clicked, q, [this] {
		showCreateCardDialog();
	});

	auto* editGroup = ribbon->addGroup(CollabWhiteboardDocument::tr("Правка"));
	undoButton = ribbon->addButton(editGroup, QStringLiteral("↶"),
		CollabWhiteboardDocument::tr("Отменить изменение доски"));
	undoButton->setObjectName(QStringLiteral("BoardUndoButton"));
	QObject::connect(undoButton, &RibbonButton::clicked, q, [this] {
		if (board()) {
			board()->undo();
		}
	});
	redoButton = ribbon->addButton(editGroup, QStringLiteral("↷"),
		CollabWhiteboardDocument::tr("Повторить отменённое изменение"));
	redoButton->setObjectName(QStringLiteral("BoardRedoButton"));
	QObject::connect(redoButton, &RibbonButton::clicked, q, [this] {
		if (board()) {
			board()->redo();
		}
	});
	copyButton = ribbon->addButton(editGroup, QStringLiteral("⧉"),
		CollabWhiteboardDocument::tr("Копировать выделенные объекты"));
	copyButton->setObjectName(QStringLiteral("BoardCopyButton"));
	QObject::connect(copyButton, &RibbonButton::clicked, q, [this] {
		if (board()) {
			board()->copySelection();
			updateEditButtons();
		}
	});
	pasteButton = ribbon->addButton(editGroup, QStringLiteral("📋"),
		CollabWhiteboardDocument::tr("Вставить объекты на доску"));
	pasteButton->setObjectName(QStringLiteral("BoardPasteButton"));
	QObject::connect(pasteButton, &RibbonButton::clicked, q, [this] {
		if (board()) {
			board()->paste();
		}
	});
	deleteButton = ribbon->addButton(editGroup, QStringLiteral("🗑"),
		CollabWhiteboardDocument::tr("Удалить выделенные объекты"));
	deleteButton->setObjectName(QStringLiteral("BoardDeleteButton"));
	QObject::connect(deleteButton, &RibbonButton::clicked, q, [this] {
		if (board()) {
			board()->removeSelected();
		}
	});

	auto* viewGroup = ribbon->addGroup(CollabWhiteboardDocument::tr("Вид"));
	auto* resetViewButton = ribbon->addButton(viewGroup, QStringLiteral("⌂"),
		CollabWhiteboardDocument::tr("Сбросить зум и панораму"));
	resetViewButton->setObjectName(QStringLiteral("BoardResetViewButton"));
	QObject::connect(resetViewButton, &RibbonButton::clicked, q, [this] {
		if (view) {
			view->resetView();
		}
	});
}

void CollabWhiteboardDocument::Private::refreshOpenMenu() {
	if (!openMenu) {
		return;
	}
	openMenu->clear();

	auto* fileAction = openMenu->addAction(
		CollabWhiteboardDocument::tr("Открыть файл…"));
	fileAction->setObjectName(QStringLiteral("BoardOpenFileAction"));
	QObject::connect(fileAction, &QAction::triggered, q, [this] {
		chooseOpenFile();
	});

	auto* recentMenu = openMenu->addMenu(CollabWhiteboardDocument::tr("Открыть заново"));
	recentMenu->setObjectName(QStringLiteral("BoardRecentMenu"));
	const auto recent = recentFiles ? recentFiles->recent(15) : QList<BoardRecentFile>();
	if (recent.isEmpty()) {
		auto* empty = recentMenu->addAction(CollabWhiteboardDocument::tr("Нет недавних досок"));
		empty->setEnabled(false);
	}
	else {
		for (const auto& file : recent) {
			const QString label = file.title.isEmpty()
				? QFileInfo(file.path).fileName() : file.title;
			auto* action = recentMenu->addAction(label);
			action->setObjectName(QStringLiteral("BoardRecentAction"));
			action->setToolTip(file.path);
			QObject::connect(action, &QAction::triggered, q,
				[this, path = file.path] { q->openFile(path); });
		}
	}

	auto* bufferMenu = openMenu->addMenu(CollabWhiteboardDocument::tr("Открыть буфер"));
	bufferMenu->setObjectName(QStringLiteral("BoardOpenBufferMenu"));
	const QStringList names = q->context()
		? q->context()->bufferNames() : QStringList();
	if (names.isEmpty()) {
		auto* empty = bufferMenu->addAction(CollabWhiteboardDocument::tr("Буферов нет"));
		empty->setEnabled(false);
	}
	else {
		for (const QString& name : names) {
			auto* action = bufferMenu->addAction(name);
			action->setObjectName(QStringLiteral("BoardOpenBufferAction"));
			QObject::connect(action, &QAction::triggered, q,
				[this, name] { q->openBuffer(name); });
		}
	}
}

void CollabWhiteboardDocument::Private::chooseOpenFile() {
	const QString selected = QFileDialog::getOpenFileName(q,
		CollabWhiteboardDocument::tr("Открыть доску"), lastDirectory,
		CollabWhiteboardDocument::tr("База доски (*.db *.board);;Все файлы (*.*)"));
	if (!selected.isEmpty()) {
		q->openFile(selected);
	}
}

void CollabWhiteboardDocument::Private::chooseSaveToBuffer() {
	if (!q->context()) {
		QMessageBox::warning(q, CollabWhiteboardDocument::tr("Сохранить в буфер"),
			CollabWhiteboardDocument::tr("У документа нет контекста"));
		return;
	}
	const QStringList names = q->context()->bufferNames();
	int current = names.indexOf(bufferName);
	if (current < 0) {
		current = 0;
	}
	bool accepted = false;
	const QString name = QInputDialog::getItem(q,
		CollabWhiteboardDocument::tr("Сохранить в буфер"),
		CollabWhiteboardDocument::tr("Имя буфера:"), names, current,
		/*editable*/ true, &accepted).trimmed();
	if (!accepted || name.isEmpty()) {
		return;
	}
	QString error;
	if (!q->saveToBuffer(name, &error)) {
		QMessageBox::warning(q, CollabWhiteboardDocument::tr("Сохранить в буфер"), error);
	}
}

void CollabWhiteboardDocument::Private::bindContentEditor(
	BoardHeaderCard* card, const QString& documentId,
	const std::shared_ptr<CommandContext>& editorContext,
	const std::shared_ptr<ContextBuffer>& buffer, DocumentWidget* document) {
	if (!card || !editorContext || !buffer) {
		return;
	}
	const QString cardId = card->id();
	ContentEditor entry;
	entry.context = editorContext;
	entry.buffer = buffer;
	entry.document = document;
	contentEditors.insert(cardId, entry);
	if (!sharedBoard || canItem(QStringLiteral("board.card.content.edit"), cardId)) {
		card->setContentDocumentId(documentId);
	}
	if (document) {
		document->setContentType(card->contentType());
	}

	std::weak_ptr<ContextBuffer> weakBuffer = buffer;
	const QPointer<DocumentWidget> editorDocument = document;
	const quint64 generation = contentGeneration;
	QObject::connect(editorContext.get(), &CommandContext::eventFired, q,
		[this, cardId, weakBuffer, editorDocument, generation](
			const QString& event) {
			if (event != CommandContext::documentSaveCompleteEvent()
				|| generation != contentGeneration) {
				return;
			}
			const auto lockedBuffer = weakBuffer.lock();
			BoardHeaderCard* target = board()
				? dynamic_cast<BoardHeaderCard*>(board()->cardById(cardId))
				: nullptr;
			if (!target || !lockedBuffer) {
				return;
			}
			QString contentType = editorDocument
				? editorDocument->contentType() : QString();
			if (contentType.isEmpty()) {
				contentType = QStringLiteral("text/plane");
			}
			if (!sharedBoard || canItem(QStringLiteral("board.card.content.edit"), cardId)) {
				target->setContent(lockedBuffer->text(),
					lockedBuffer->mimeTypes(), contentType);
			}
		});
}

void CollabWhiteboardDocument::Private::openContentDocument(
	BoardHeaderCard* card) {
	if (!card || !board() || board()->cardById(card->id()) != card) {
		return;
	}
	if (sharedBoard && !canItem(QStringLiteral("board.card.content.read"), card->id())) {
		return;
	}
	MainWindow* window = findMainWindow(q);
	if (!window) {
		qWarning() << "CollabWhiteboardDocument: MainWindow is unavailable";
		return;
	}

	const QString cardId = card->id();
	auto existing = contentEditors.find(cardId);
	if (existing != contentEditors.end()) {
		if (existing->document) {
			window->showWidget(card->contentDocumentId());
			return;
		}
		contentEditors.erase(existing);
	}

	// Редактор уже открыт (например, восстановлен из сессии): подключаем к
	// его контексту общий буфер, не создавая второй документ.
	const QString restoredId = card->contentDocumentId();
	if (!restoredId.isEmpty()) {
		if (auto* document = window->document(restoredId)) {
			if (const auto editorContext = window->documentContext(restoredId)) {
				auto buffer = std::make_shared<ContextBuffer>(card->content());
				buffer->setMimeTypes(card->contentMimeTypes());
				if (editorContext->setBuffer(QStringLiteral("data"), buffer)) {
					bindContentEditor(card, restoredId, editorContext, buffer,
						document);
					window->showWidget(restoredId);
					return;
				}
			}
		}
	}

	QString documentId;
	QWidget* created = window->createDocumentFromDialog(
		{ QStringLiteral("buffer-editor") }, &documentId, q->context(),
		{ { QStringLiteral("data"), card->content() } });
	if (!created || documentId.isEmpty()) {
		return;
	}
	const auto editorContext = window->documentContext(documentId);
	if (!editorContext) {
		return;
	}
	auto buffer = std::make_shared<ContextBuffer>(card->content());
	buffer->setMimeTypes(card->contentMimeTypes());
	if (!editorContext->setBuffer(QStringLiteral("data"), buffer)) {
		return;
	}

	bindContentEditor(card, documentId, editorContext, buffer,
		qobject_cast<DocumentWidget*>(created));
	if (auto* area = window->documentArea()) {
		if (auto* document = qobject_cast<DocumentWidget*>(created)) {
			area->setCurrentDocument(document);
		}
	}
}

void CollabWhiteboardDocument::Private::showCreateCardDialog() {
	if (sharedBoard && (!canCreateKind(QStringLiteral("text"))
		&& !canCreateKind(QStringLiteral("header"))
		&& !canCreateKind(QStringLiteral("line")))) {
		return;
	}
	BoardCardDialog dialog(q);
	if (dialog.exec() != QDialog::Accepted) {
		return;
	}
	const BoardCardDialog::Result spec = dialog.result();
	if (sharedBoard) {
		QString kind = QStringLiteral("text");
		if (spec.type == BoardCardDialog::CardType::HeaderCard) {
			kind = QStringLiteral("header");
		}
		else if (spec.type == BoardCardDialog::CardType::Line) {
			kind = QStringLiteral("line");
		}
		if (!canCreateKind(kind)) {
			return;
		}
	}
	Board* target = board();
	if (!target) {
		return;
	}

	const QPointF center = view->viewCenterInBoard();
	BoardItem* created = nullptr;
	target->beginBatch();
	switch (spec.type) {
	case BoardCardDialog::CardType::TextCard: {
		auto* card = target->addTextCard(
			QRectF(center - QPointF(120.0, 60.0), QSizeF(240.0, 120.0)),
			spec.text);
		if (!spec.caption.isEmpty()) {
			card->setCaption(spec.caption);
			card->setCaptionPlacement(spec.captionPlacement);
		}
		if (spec.background.isValid()) {
			card->setBackground(spec.background);
		}
		created = card;
		break;
	}
	case BoardCardDialog::CardType::HeaderCard: {
		auto* card = target->addHeaderCard(
			QRectF(center - QPointF(130.0, 28.0), QSizeF(260.0, 56.0)),
			spec.title);
		if (spec.background.isValid()) {
			card->setBackground(spec.background);
		}
		created = card;
		break;
	}
	case BoardCardDialog::CardType::Line: {
		const qreal half = spec.lineLength / 2.0;
		created = target->addLine(center - QPointF(half, 0.0),
			center + QPointF(half, 0.0));
		break;
	}
	}
	target->endBatch();

	if (created) {
		target->selectOnly(QList<BoardItem*>{ created });
		view->setFocus(Qt::OtherFocusReason);
		view->update();
	}
}

CollabWhiteboardDocument::CollabWhiteboardDocument(CollabService* service,
	DatabasesService* databases, BoardRecentFilesService* recentFiles,
	QWidget* parent, CollabHostService* host, const QString& collabServiceId,
	const QString& collabDocumentId)
	: DocumentWidget(parent)
	, d(std::make_unique<Private>()) {
	d->q = this;
	d->databases = databases;
	d->recentFiles = recentFiles;
	d->collabHost = host;
	d->collabServiceId = collabServiceId;
	d->collabDocumentId = collabDocumentId;
	d->sharedBoard = host && !collabServiceId.isEmpty();

	d->widget = new CollabWhiteboardWidget(service, this);
	d->widget->setObjectName(QStringLiteral("CollabWhiteboardWidget"));
	d->view = d->widget->boardView();
	d->view->setObjectName(QStringLiteral("BoardView"));
	d->propertiesRefreshTimer.setSingleShot(true);
	d->propertiesRefreshTimer.setInterval(30);
	QObject::connect(&d->propertiesRefreshTimer, &QTimer::timeout, this,
		[this] {
			// Не перестраиваем панель на каждом новом объекте под рамкой:
			// ждём, пока выделение рамкой завершится.
			if (d->view && d->view->rubberBandActive()) {
				d->propertiesRefreshTimer.start();
				return;
			}
			emit propertiesChanged();
		});
	d->boardSendTimer.setSingleShot(true);
	d->boardSendTimer.setInterval(16);
	QObject::connect(&d->boardSendTimer, &QTimer::timeout, this,
		[this] {
			d->flushBoardOperations();
		});
	d->lockRenewTimer.setInterval(5000);
	QObject::connect(&d->lockRenewTimer, &QTimer::timeout, this, [this] {
		if (!d->collabHost) {
			return;
		}
		for (const auto& itemId : d->localLockedItems) {
			d->collabHost->acquireLock(d->collabServiceId, d->collabDocumentId,
				itemId, nullptr);
		}
		// Раз в 5 секунд сверяем флаги чужого захвата с реестром аренды. Так
		// «залипший» remote-лок снимается сам: отказ, истёкшая аренда или
		// потерянное уведомление больше не держат элемент заблокированным
		// навсегда.
		d->applyRemoteLocks();
	});
	d->autosaveTimer.setInterval(60000);
	QObject::connect(&d->autosaveTimer, &QTimer::timeout, this, [this] {
		if (d->collabHost && d->storage && !d->restoring) {
			d->saveCurrent();
		}
	});
	QObject::connect(d->view->board(), &Board::changed, this, [this] {
		if (d->restoring) {
			return;
		}
		d->scheduleBoardSend();
		if (d->sharedBoard) {
			setModified(false);
		}
		else if (d->view->board()->revision() != d->savedRevision) {
			setModified(true);
		}
		d->updateEditButtons();
	});
	QObject::connect(d->view->board(), &Board::selectionChanged, this,
		[this] {
			d->updateEditButtons();
			if (d->restoring) {
				return;
			}
			d->syncSelectionLocks();
			if (d->view && d->view->rubberBandActive()) {
				d->propertiesRefreshTimer.start();
				return;
			}
			emit propertiesChanged();
		});
	QObject::connect(d->view, &BoardView::contentRequested, this,
		[this](BoardHeaderCard* card) { d->openContentDocument(card); });
	QObject::connect(d->view->board(), &Board::optionsChanged, this, [this] {
		d->updateEditButtons();
	});

	if (d->collabHost && !d->collabServiceId.isEmpty()) {
		const QJsonObject state = d->collabHost->boardState(d->collabServiceId,
			d->collabDocumentId);
		if (!state.isEmpty()) {
			d->restoring = true;
			QString error;
			if (!d->view->board()->fromJson(state, &error)) {
				qWarning() << "CollabWhiteboardDocument: не удалось применить доску:"
					<< error;
			}
			d->restoring = false;
		}
		QObject::connect(d->collabHost, &CollabHostService::boardStateChanged,
			this, [this](const QString& serviceId, const QString& documentId) {
				d->applyRemoteBoard(serviceId, documentId);
			});
		QObject::connect(d->collabHost,
			&CollabHostService::replicaOperationReceived, this,
			[this](const PeerId& peer, const ReplicaOp& op) {
				d->applyBoardOperation(peer, op);
			});
		QObject::connect(d->collabHost, &CollabHostService::locksChanged,
			this, [this](const QString& serviceId, const QString& documentId) {
				if (serviceId == d->collabServiceId
					&& documentId == d->collabDocumentId) {
					d->applyRemoteLocks();
				}
			});
		QObject::connect(d->collabHost, &CollabHostService::authorityChanged,
			this, [this](const QString& serviceId) {
				if (serviceId == d->collabServiceId) {
					d->applyRights();
				}
			});
		QObject::connect(d->collabHost, &CollabHostService::accessChanged,
			this, [this](const QString& serviceId) {
				if (serviceId == d->collabServiceId) {
					d->applyRights();
					if (d->collabHost && d->board()
						&& d->collabHost->can(serviceId, QStringLiteral("board.view"))
						&& d->board()->items().empty()) {
						d->applyRemoteBoard(serviceId, d->collabDocumentId);
					}
				}
			});
		QObject::connect(d->collabHost, &CollabHostService::servicesChanged,
			this, [this] { d->syncSharedTitle(); });
		QObject::connect(d->collabHost, &CollabHostService::remoteCatalogChanged,
			this, [this](const PeerId&) { d->syncSharedTitle(); });
		QObject::connect(d->collabHost, &CollabHostService::joinedServicesChanged,
			this, [this] { d->syncSharedTitle(); });
		QObject::connect(d->collabHost, &CollabHostService::lockDenied,
			this, [this](const QString& serviceId, const QString& documentId,
				const QString& itemId, const QString&, qint64,
				const QString& reason) {
				if (serviceId != d->collabServiceId
					|| documentId != d->collabDocumentId) {
					return;
				}
				// Отказ не доказывает, что элемент занят: он приходит и на
				// release/renew, и при нехватке прав. Свою аренду забываем, а
				// флаг чужого захвата выставляем только по факту из реестра,
				// иначе элемент навсегда остаётся «залоченным» и не
				// выделяется, хотя лок давно снят.
				d->localLockedItems.remove(itemId);
				qWarning() << "CollabWhiteboardDocument: лок отклонён:"
					<< itemId << reason;
				d->applyRemoteLocks();
			});
		d->applyRemoteLocks();
		d->applyRights();
		d->lockRenewTimer.start();
		if (d->collabHost->isServiceHostedLocally(d->collabServiceId)) {
			d->bindSharedStorage();
			d->autosaveTimer.start();
		}
		d->setupPresence();
	}

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	d->createRibbon();
	layout->addWidget(d->ribbon, 0);
	if (d->sharedBoard) {
		d->authorityBanner = new CollabAuthorityBanner(d->collabHost, d->collabServiceId, this);
		layout->addWidget(d->authorityBanner, 0);
	}
	layout->addWidget(d->widget, 1);
	d->updateEditButtons();
}

CollabWhiteboardDocument::~CollabWhiteboardDocument() {
	if (d) {
		if (d->collabHost && !d->collabServiceId.isEmpty()
			&& !d->collabHost->isServiceHostedLocally(d->collabServiceId)) {
			d->collabHost->leaveService(d->collabServiceId);
		}
		d->releaseLocalLocks();
		d->lockRenewTimer.stop();
		d->boardSendTimer.stop();
		d->presenceSendTimer.stop();
	}
}

bool CollabWhiteboardDocument::eventFilter(QObject* watched, QEvent* event) {
	if (d->view && watched == d->view) {
		if (event->type() == QEvent::MouseMove) {
			auto* mouseEvent = static_cast<QMouseEvent*>(event);
			d->lastCursorBoard = d->view->toBoard(mouseEvent->position());
			d->cursorInside = true;
		}
		else if (event->type() == QEvent::Leave) {
			d->cursorInside = false;
		}
		else if (event->type() == QEvent::Resize || event->type() == QEvent::Move) {
			if (d->presenceOverlay) {
				d->presenceOverlay->setGeometry(0, 0, d->view->width(), d->view->height());
				d->presenceOverlay->raise();
			}
		}
	}
	return DocumentWidget::eventFilter(watched, event);
}

void CollabWhiteboardDocument::closeEvent(QCloseEvent* event) {
	if (d->view) {
		d->view->commitEditing();
	}
	if (d->collabHost && d->storage) {
		d->saveCurrent();
	}
	DocumentWidget::closeEvent(event);
	if (event->isAccepted() && d->collabHost
		&& !d->collabServiceId.isEmpty()
		&& !d->collabHost->isServiceHostedLocally(d->collabServiceId)) {
		d->collabHost->leaveService(d->collabServiceId);
	}
}

bool CollabWhiteboardDocument::maybeClose() {
	if (d->sharedBoard) {
		if (d->collabHost && d->storage) {
			d->saveCurrent();
		}
		setModified(false);
		return true;
	}
	return DocumentWidget::maybeClose();
}

CollabWhiteboardWidget* CollabWhiteboardDocument::widget() const {
	return d->widget;
}

Board* CollabWhiteboardDocument::board() const {
	return d->board();
}

BoardView* CollabWhiteboardDocument::boardView() const {
	return d->view;
}

void CollabWhiteboardDocument::newBoard() {
	if (d->sharedBoard) {
		// Общая доска получает содержимое из storageRef сервиса; создание
		// новой локальной доски не должно затирать её состояние.
		d->bindSharedStorage();
		d->initBoardReplica();
		return;
	}
	d->storage.reset();
	d->path.clear();
	d->bufferName.clear();

	d->restoring = true;
	board()->clear();
	board()->clearUndoStack();
	d->restoring = false;
	d->unlockOfflineBoard();
	d->ensureDefaultStorage();
	if (d->storage) {
		d->saveCurrent();
	}

	if (!d->storage) {
		d->setPathVariable(QString());
		setTitle(tr("Без имени"));
	}
	if (d->view) {
		d->view->resetView();
	}
	d->initBoardReplica();
	d->markSaved();
	emit propertiesChanged();
	if (d->view) {
		d->view->setFocus(Qt::OtherFocusReason);
		d->view->update();
	}
}

bool CollabWhiteboardDocument::openFile(const QString& path) {
	if (path.trimmed().isEmpty()) {
		return false;
	}
	if (!d->confirmDiscard()) {
		return false;
	}

	const QString absolute = QFileInfo(path).absoluteFilePath();
	const QFileInfo info(absolute);
	if (!info.exists() || !info.isFile() || info.size() == 0) {
		QMessageBox::warning(this, tr("Открыть доску"),
			tr("Файл базы доски не найден или пуст:\n%1").arg(absolute));
		return false;
	}

	QString error;
	if (!BoardDatabaseStorage::isBoardFile(absolute, &error)) {
		QMessageBox::warning(this, tr("Открыть доску"), error);
		return false;
	}

	auto storage = std::make_unique<BoardDatabaseStorage>(d->databases, absolute);
	const auto bytes = storage->load(&error);
	if (!bytes.has_value()) {
		QMessageBox::warning(this, tr("Открыть доску"), error);
		return false;
	}
	Private::LoadState state;
	if (!d->applyBytes(*bytes, &state, &error)) {
		QMessageBox::warning(this, tr("Открыть доску"), error);
		return false;
	}

	d->storage = std::move(storage);
	d->path = absolute;
	d->bufferName.clear();
	d->unlockOfflineBoard();
	d->registerBoardDatabase(absolute);
	d->lastDirectory = info.absolutePath();
	d->setPathVariable(absolute);
	setTitle(state.title.isEmpty() ? info.fileName() : state.title);
	d->syncSharedTitle();
	if (state.hasView && d->view) {
		d->view->setViewState(state.zoom, state.origin);
	}
	d->initBoardReplica();
	d->markSaved();
	d->recordRecent();
	emit propertiesChanged();
	if (d->view) {
		d->view->setFocus(Qt::OtherFocusReason);
	}
	return true;
}

bool CollabWhiteboardDocument::openBuffer(const QString& name) {
	const QString bufferName = name.trimmed();
	if (bufferName.isEmpty() || !context()) {
		return false;
	}
	if (!d->confirmDiscard()) {
		return false;
	}

	auto storage = std::make_unique<BoardBufferStorage>(context(), bufferName);
	QString error;
	const auto bytes = storage->load(&error);
	if (!bytes.has_value()) {
		QMessageBox::warning(this, tr("Открыть доску"), error);
		return false;
	}
	Private::LoadState state;
	if (!d->applyBytes(*bytes, &state, &error)) {
		QMessageBox::warning(this, tr("Открыть доску"), error);
		return false;
	}

	d->storage = std::move(storage);
	d->path.clear();
	d->bufferName = bufferName;
	d->setPathVariable(QString());
	setTitle(state.title.isEmpty()
		? displayTitleForBuffer(bufferName) : state.title);
	d->syncSharedTitle();
	if (state.hasView && d->view) {
		d->view->setViewState(state.zoom, state.origin);
	}
	d->initBoardReplica();
	d->markSaved();
	emit propertiesChanged();
	if (d->view) {
		d->view->setFocus(Qt::OtherFocusReason);
	}
	return true;
}

bool CollabWhiteboardDocument::saveToBuffer(const QString& name, QString* error) {
	if (error) {
		error->clear();
	}
	const QString bufferName = name.trimmed();
	if (bufferName.isEmpty() || !context()) {
		if (error) {
			*error = tr("Не задано имя буфера");
		}
		return false;
	}

	if (d->view) {
		d->view->commitEditing();
	}

	auto storage = std::make_unique<BoardBufferStorage>(context(), bufferName);
	if (!storage->save(d->serialize(), error)) {
		return false;
	}

	d->storage = std::move(storage);
	d->path.clear();
	d->bufferName = bufferName;
	d->setPathVariable(QString());
	setTitle(displayTitleForBuffer(bufferName));
	d->markSaved();
	emit propertiesChanged();
	if (auto context = this->context()) {
		context->fireEvent(CommandContext::documentSaveCompleteEvent());
	}
	return true;
}

bool CollabWhiteboardDocument::save() {
	if (d->view) {
		d->view->commitEditing();
	}
	if (d->sharedBoard) {
		return d->storage ? d->saveCurrent() : true;
	}
	if (!d->storage) {
		return saveAs();
	}
	return d->saveCurrent();
}

bool CollabWhiteboardDocument::saveAs() {
	if (d->sharedBoard) {
		return false;
	}
	if (d->view) {
		d->view->commitEditing();
	}

	QString suggested = d->path;
	if (suggested.isEmpty()) {
		QString base = title();
		if (base.isEmpty() || base == tr("Без имени")
			|| base.startsWith(tr("Буфер:"))) {
			base = QStringLiteral("board");
		}
		suggested = QDir(d->lastDirectory).filePath(base + QString::fromLatin1(kBoardExtension));
	}

	QString selected = QFileDialog::getSaveFileName(this,
		tr("Сохранить доску"), suggested,
		tr("База доски (*.db);;Все файлы (*.*)"));
	if (selected.isEmpty()) {
		return false;
	}
	if (QFileInfo(selected).suffix().isEmpty()) {
		selected += QString::fromLatin1(kBoardExtension);
	}

	const QString absolute = QFileInfo(selected).absoluteFilePath();
	const QFileInfo info(absolute);
	if (info.exists() && info.size() > 0) {
		QString error;
		if (!BoardDatabaseStorage::isBoardFile(absolute, &error)) {
			QMessageBox::warning(this, tr("Сохранить доску"), error);
			return false;
		}
	}

	auto storage = std::make_unique<BoardDatabaseStorage>(d->databases, absolute);
	QString error;
	if (!storage->save(d->serialize(), &error)) {
		QMessageBox::warning(this, tr("Сохранить доску"), error);
		return false;
	}

	d->storage = std::move(storage);
	d->path = absolute;
	d->bufferName.clear();
	d->lastDirectory = info.absolutePath();
	d->setPathVariable(absolute);
	setTitle(QFileInfo(absolute).fileName());
	d->markSaved();
	d->recordRecent();
	emit propertiesChanged();
	if (auto context = this->context()) {
		context->fireEvent(CommandContext::documentSaveCompleteEvent());
	}
	return true;
}

void CollabWhiteboardDocument::refresh() {
	if (!d->confirmDiscard()) {
		return;
	}
	d->reloadCurrent();
}

QWidget* CollabWhiteboardDocument::createPropertiesEditor(QWidget* parent) {
	auto* widget = new QWidget(parent);
	auto* layout = new QVBoxLayout(widget);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(8);

	auto* form = new QFormLayout;
	form->setContentsMargins(0, 0, 0, 0);

	auto* location = new QLabel(d->locationDescription(), widget);
	location->setTextInteractionFlags(Qt::TextSelectableByMouse);
	location->setWordWrap(true);
	form->addRow(tr("Расположение:"), location);

	auto* storageKind = new QLabel(d->storage
		? (d->storage->kind() == QLatin1String("database")
			? tr("База данных") : tr("Буфер контекста"))
		: tr("Не сохранено"), widget);
	form->addRow(tr("Хранилище:"), storageKind);

	Board* target = board();
	form->addRow(tr("Элементов:"),
		new QLabel(QString::number(target ? target->itemCount() : 0), widget));
	form->addRow(tr("Связей:"),
		new QLabel(QString::number(target ? target->connections().size() : 0), widget));

	auto* grid = new QCheckBox(widget);
	grid->setObjectName(QStringLiteral("BoardPropertiesGrid"));
	if (target) {
		grid->setChecked(target->gridVisible());
		QObject::connect(grid, &QCheckBox::toggled, target,
			[this](bool checked) {
				if (board()) {
					board()->setGridVisible(checked);
				}
			});
		QObject::connect(target, &Board::optionsChanged, grid, [this, grid] {
			if (!board()) {
				return;
			}
			const QSignalBlocker blocker(grid);
			grid->setChecked(board()->gridVisible());
		});
		QObject::connect(d->collabHost, &CollabHostService::accessChanged, this,
			[this](const QString& serviceId) {
				if (serviceId == d->collabServiceId) {
					d->applyRights();
				}
			});
		d->applyRights();
	}
	form->addRow(tr("▦  Показать сетку:"), grid);
	layout->addLayout(form);


	layout->addStretch(1);
	return widget;
}

QWidget* CollabWhiteboardDocument::createActiveObjectEditor(QWidget* parent) {
	auto* widget = new QWidget(parent);
	auto* layout = new QVBoxLayout(widget);
	layout->setContentsMargins(0, 0, 0, 0);
	Board* target = board();

	auto* objectForm = new QFormLayout;
	objectForm->setContentsMargins(0, 0, 0, 0);

	if (!target) {
		objectForm->addRow(new QLabel(tr("Доска недоступна"), widget));
	}
	else if (const BoardConnection* connection = target->selectedConnection()) {
		const QString connectionId = connection->id;
		auto* routing = new QComboBox(widget);
		routing->setObjectName(QStringLiteral("BoardPropertiesConnectionRouting"));
		routing->addItem(tr("─  Прямая"),
			static_cast<int>(BoardConnectionRouting::Straight));
		routing->addItem(tr("⌒  Плавная"),
			static_cast<int>(BoardConnectionRouting::Curved));
		routing->addItem(tr("∟  Под прямым углом"),
			static_cast<int>(BoardConnectionRouting::Orthogonal));
		const int index = routing->findData(
			static_cast<int>(connection->routing));
		if (index >= 0) {
			routing->setCurrentIndex(index);
		}
		QObject::connect(routing, &QComboBox::currentIndexChanged, target,
			[this, routing, connectionId](int) {
				if (board()) {
					board()->setConnectionRouting(connectionId,
						static_cast<BoardConnectionRouting>(
							routing->currentData().toInt()));
				}
			});
		objectForm->addRow(tr("Тип связи:"), routing);
		objectForm->addRow(tr("Связь:"),
			new QLabel(QStringLiteral("%1 → %2").arg(
				connection->fromCardId, connection->toCardId), widget));
	}
	else if (target->selectedCount() == 1) {
		BoardItem* item = target->selectedItems().front();
		if (auto* card = dynamic_cast<BoardCard*>(item)) {
			const bool headerCard = dynamic_cast<BoardHeaderCard*>(card) != nullptr;
			objectForm->addRow(tr("Тип:"), new QLabel(headerCard
				? tr("Карточка-заголовок") : tr("Карточка"), widget));
			const QRectF rect = card->rect();
			auto* x = new QDoubleSpinBox(widget);
			auto* y = new QDoubleSpinBox(widget);
			auto* width = new QDoubleSpinBox(widget);
			auto* height = new QDoubleSpinBox(widget);
			for (auto* box : { x, y, width, height }) {
				box->setDecimals(1);
				box->setRange(-1000000.0, 1000000.0);
				box->setSingleStep(10.0);
			}
			width->setRange(1.0, 1000000.0);
			height->setRange(1.0, 1000000.0);
			x->setValue(rect.x());
			y->setValue(rect.y());
			width->setValue(rect.width());
			height->setValue(rect.height());
			height->setEnabled(card->verticalResizeAllowed());
			if (!card->verticalResizeAllowed()) {
				height->setToolTip(tr("Высота этого типа карточки фиксирована"));
			}
			const auto applyRect = [card, x, y, width, height] {
				const QRectF value(x->value(), y->value(),
					qMax(1.0, width->value()), qMax(1.0, height->value()));
				if (value != card->rect()) {
					card->setRect(value);
				}
			};
			QObject::connect(x, &QDoubleSpinBox::valueChanged, widget,
				[applyRect](double) { applyRect(); });
			QObject::connect(y, &QDoubleSpinBox::valueChanged, widget,
				[applyRect](double) { applyRect(); });
			QObject::connect(width, &QDoubleSpinBox::valueChanged, widget,
				[applyRect](double) { applyRect(); });
			QObject::connect(height, &QDoubleSpinBox::valueChanged, widget,
				[applyRect](double) { applyRect(); });
			objectForm->addRow(tr("X:"), x);
			objectForm->addRow(tr("Y:"), y);
			objectForm->addRow(tr("Ширина:"), width);
			objectForm->addRow(tr("Высота:"), height);
			if (auto* header = dynamic_cast<BoardHeaderCard*>(card)) {
				auto* contentRow = new QWidget(widget);
				auto* contentLayout = new QHBoxLayout(contentRow);
				contentLayout->setContentsMargins(0, 0, 0, 0);
				auto* contentButton = new QPushButton(
					tr("📄  Открыть контент…"), contentRow);
				contentButton->setObjectName(
					QStringLiteral("BoardPropertiesContent"));
				QObject::connect(contentButton, &QPushButton::clicked, this,
					[this, header] { d->openContentDocument(header); });
				contentLayout->addWidget(contentButton);
				contentLayout->addStretch(1);
				objectForm->addRow(tr("Контент:"), contentRow);
			}
		}
		else if (auto* line = dynamic_cast<BoardLine*>(item)) {
			objectForm->addRow(tr("Тип:"), new QLabel(tr("Линия"), widget));
			auto* startX = new QDoubleSpinBox(widget);
			auto* startY = new QDoubleSpinBox(widget);
			auto* endX = new QDoubleSpinBox(widget);
			auto* endY = new QDoubleSpinBox(widget);
			auto* lineWidth = new QDoubleSpinBox(widget);
			for (auto* box : { startX, startY, endX, endY }) {
				box->setDecimals(1);
				box->setRange(-1000000.0, 1000000.0);
				box->setSingleStep(10.0);
			}
			lineWidth->setRange(0.5, 100.0);
			lineWidth->setDecimals(1);
			startX->setValue(line->start().x());
			startY->setValue(line->start().y());
			endX->setValue(line->end().x());
			endY->setValue(line->end().y());
			lineWidth->setValue(line->width());

			auto makePointStyle = [this, widget](BoardLinePointStyle current) {
				auto* combo = new QComboBox(widget);
				combo->addItem(tr("Без указателя"), static_cast<int>(BoardLinePointStyle::None));
				combo->addItem(tr("Точка"), static_cast<int>(BoardLinePointStyle::Dot));
				combo->addItem(tr("Ромб"), static_cast<int>(BoardLinePointStyle::Diamond));
				combo->addItem(tr("Указатель"), static_cast<int>(BoardLinePointStyle::Arrow));
				const int index = combo->findData(static_cast<int>(current));
				if (index >= 0) {
					combo->setCurrentIndex(index);
				}
				return combo;
			};
			auto* startStyle = makePointStyle(line->startPointStyle());
			startStyle->setObjectName(QStringLiteral("BoardPropertiesLineStartPointStyle"));
			auto* endStyle = makePointStyle(line->endPointStyle());
			endStyle->setObjectName(QStringLiteral("BoardPropertiesLineEndPointStyle"));
			auto* lineStyle = new QComboBox(widget);
			lineStyle->setObjectName(QStringLiteral("BoardPropertiesLineStyle"));
			lineStyle->addItem(tr("Сплошная"), static_cast<int>(BoardLineStyle::Solid));
			lineStyle->addItem(tr("Пунктирная"), static_cast<int>(BoardLineStyle::Dashed));
			const int styleIndex = lineStyle->findData(static_cast<int>(line->lineStyle()));
			if (styleIndex >= 0) {
				lineStyle->setCurrentIndex(styleIndex);
			}

			const auto applyLine = [line, startX, startY, endX, endY, lineWidth] {
				line->setStart(QPointF(startX->value(), startY->value()));
				line->setEnd(QPointF(endX->value(), endY->value()));
				line->setWidth(lineWidth->value());
			};
			for (auto* box : { startX, startY, endX, endY, lineWidth }) {
				QObject::connect(box, &QDoubleSpinBox::valueChanged, widget,
					[applyLine](double) { applyLine(); });
			}
			QObject::connect(startStyle, &QComboBox::currentIndexChanged, widget,
				[line, startStyle](int) {
					line->setStartPointStyle(static_cast<BoardLinePointStyle>(
						startStyle->currentData().toInt()));
				});
			QObject::connect(endStyle, &QComboBox::currentIndexChanged, widget,
				[line, endStyle](int) {
					line->setEndPointStyle(static_cast<BoardLinePointStyle>(
						endStyle->currentData().toInt()));
				});
			QObject::connect(lineStyle, &QComboBox::currentIndexChanged, widget,
				[line, lineStyle](int) {
					line->setLineStyle(static_cast<BoardLineStyle>(
						lineStyle->currentData().toInt()));
				});

			objectForm->addRow(tr("A X:"), startX);
			objectForm->addRow(tr("A Y:"), startY);
			objectForm->addRow(tr("A указатель:"), startStyle);
			objectForm->addRow(tr("B X:"), endX);
			objectForm->addRow(tr("B Y:"), endY);
			objectForm->addRow(tr("B указатель:"), endStyle);
			objectForm->addRow(tr("Тип линии:"), lineStyle);
			objectForm->addRow(tr("Толщина:"), lineWidth);
		}
	}
	else if (target->selectedCount() == 0) {
		objectForm->addRow(new QLabel(tr("Объект не выбран"), widget));
	}
	else {
		objectForm->addRow(new QLabel(
			tr("Выбрано объектов: %1").arg(target->selectedCount()), widget));
	}
	layout->addLayout(objectForm);
	layout->addStretch(1);
	return widget;
}

QList<DocumentPropertyGroup> CollabWhiteboardDocument::createPropertyGroups(QWidget* parent) {
	DocumentPropertyGroup group;
	group.id = QStringLiteral("active-object");
	group.title = tr("Активный объект");
	group.editor = createActiveObjectEditor(parent);
	group.expanded = true;
	return { group };
}

void CollabWhiteboardDocument::onContextAttached() {
	d->initialized = false;
	if (auto context = this->context()) {
		d->hostPeer = normalizePeerId(
			context->variable(QStringLiteral("collab.host")).toByteArray());
		if (d->collabServiceId.isEmpty()) {
			context->setVariableAlias(QStringLiteral("location"),
				QString::fromLatin1(kPathVariable));
		}
	}

	d->loadTheme();

	const QString path = hasVariable(QString::fromLatin1(kPathVariable))
		? variable(QString::fromLatin1(kPathVariable)).toString()
		: QString();
	if (!path.trimmed().isEmpty()) {
		if (!openFile(path)) {
			d->setPathVariable(QString());
			newBoard();
		}
	}
	else {
		if (d->sharedBoard) {
			d->bindSharedStorage();
		}
		else {
			newBoard();
		}
	}
	d->initBoardReplica();
	d->applyRights();
	d->syncSharedTitle();
	d->initialized = true;
	// MainWindow перезаписывает title типовым «Доска» уже после setContext.
	QTimer::singleShot(0, this, [this] { d->syncSharedTitle(); });
}

void CollabWhiteboardDocument::onContextVariableChanged(const QString& name,
	const QVariant& value) {
	if (name != QLatin1String(kPathVariable) || d->updatingPath
		|| !d->initialized) {
		return;
	}

	const QString path = value.toString().trimmed();
	if (path.isEmpty()) {
		if (!d->path.isEmpty() || !d->bufferName.isEmpty()) {
			newBoard();
		}
		return;
	}

	const QString absolute = QFileInfo(path).absoluteFilePath();
	if (absolute == d->path) {
		return;
	}
	if (!openFile(absolute)) {
		d->setPathVariable(d->path);
	}
}

QList<DocumentVariable> CollabWhiteboardDocumentMetadata::variables() const {
	return {
		{ QStringLiteral("path"),
			{ QString::fromLatin1(DocumentVariableMime::kFilePath) } },
		{ QStringLiteral("location"),
			{ QString::fromLatin1(DocumentVariableMime::kFilePath) } },
	};
}

QStringList CollabWhiteboardDocumentMetadata::restoreVariables() const {
	return { QStringLiteral("path") };
}
