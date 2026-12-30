#include "Content/CollabModule/widgets/collab_presence_overlay.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/services/collab_names_service.h"
#include "Libs/Collab/collab_presence.h"
#include "Libs/Net/net_types.h"

#include <QDateTime>
#include <QHash>
#include <QInputDialog>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSet>
#include <QTimer>

#include <utility>

namespace {

constexpr int kAnimationIntervalMs = 16;

QString peerKeyText(const QByteArray& peerId) {
	return QString::fromLatin1(peerId.toHex());
}

} // namespace

class CollabPresenceOverlay::Private {
public:
	struct AnimatedCursor {
		QPointF current;
		QPointF target;
		qint64 targetSetMs = 0;
		bool initialized = false;
	};

	CollabHostService* host = nullptr;
	CollabPresenceOverlay* q = nullptr;
	CollabNamesService* names = nullptr;
	QString serviceId;
	QString documentId;
	std::function<QPointF(const QPointF&)> transform;
	QTimer timer;
	QHash<QString, AnimatedCursor> cursors;
	QHash<QString, QRectF> labelRects;
	QHash<QString, QString> labelSubjects;
	bool showObservers = true;
	QByteArray localSelfPeer;

	QPointF mapPoint(const QPointF& point) const {
		return transform ? transform(point) : point;
	}

	QString subjectFor(const CollabPresence& presence) const {
		if (!host) {
			return QStringLiteral("peer:%1").arg(presence.peerId);
		}
		return host->subjectForPeer(normalizePeerId(presence.peerId.toLatin1()));
	}

	QString displayName(const CollabPresence& presence) const {
		const QString subject = subjectFor(presence);
		if (names) {
			return names->displayName(subject, presence.name);
		}
		if (!presence.name.isEmpty()) {
			return presence.name;
		}
		return QStringLiteral("Участник %1").arg(presence.peerId.left(4));
	}

	QColor colorFor(const CollabPresence& presence) const {
		const QString subject = subjectFor(presence);
		if (names) {
			return QColor(names->colorForSubject(subject));
		}
		if (!presence.color.isEmpty()) {
			return QColor(presence.color);
		}
		return QColor(QStringLiteral("#61afef"));
	}

	void animate() {
		const qint64 now = QDateTime::currentMSecsSinceEpoch();
		bool changed = false;
		for (auto& cursor : cursors) {
			if (!cursor.initialized || cursor.current == cursor.target) {
				continue;
			}
			if (cursor.targetSetMs > 0 && now - cursor.targetSetMs > 300) {
				cursor.current = cursor.target;
				changed = true;
				continue;
			}
			const QPointF delta = cursor.target - cursor.current;
			if (delta.manhattanLength() < 0.3) {
				cursor.current = cursor.target;
			}
			else {
				cursor.current += delta * 0.35;
			}
			changed = true;
		}
		if (changed && q) {
			q->update();
		}
	}
};

CollabPresenceOverlay::CollabPresenceOverlay(CollabHostService* host,
	CollabNamesService* names, const QString& serviceId,
	const QString& documentId, QWidget* parent)
	: QWidget(parent)
	, d(std::make_unique<Private>()) {
	d->host = host;
	d->q = this;
	d->names = names;
	d->serviceId = serviceId;
	d->documentId = documentId;
	// Полностью прозрачный для мыши слой: панорама, выделение и drag на холсте
	// не блокируются курсорами, переименование подписи выполняется через сервис имён.
	setAttribute(Qt::WA_TransparentForMouseEvents, true);
	setMouseTracking(false);

	d->timer.setInterval(kAnimationIntervalMs);
	connect(&d->timer, &QTimer::timeout, this, [this] { d->animate(); });
	d->timer.start();

	if (host) {
		connect(host, &CollabHostService::presenceChanged, this,
			[this](const QString& service, const QString& document) {
				if (service == d->serviceId && document == d->documentId) {
					refresh();
				}
			});
	}
	if (names) {
		connect(names, &CollabNamesService::aliasesChanged, this,
			&CollabPresenceOverlay::refresh);
	}
	refresh();
}

CollabPresenceOverlay::~CollabPresenceOverlay() = default;

void CollabPresenceOverlay::setTransform(
	std::function<QPointF(const QPointF&)> transform) {
	d->transform = std::move(transform);
	refresh();
}

void CollabPresenceOverlay::setShowObservers(bool show) {
	if (d->showObservers == show) {
		return;
	}
	d->showObservers = show;
	update();
}

QString CollabPresenceOverlay::serviceId() const {
	return d->serviceId;
}

QString CollabPresenceOverlay::documentId() const {
	return d->documentId;
}

void CollabPresenceOverlay::refresh() {
	if (!d->host) {
		d->cursors.clear();
		update();
		return;
	}
	d->localSelfPeer = normalizePeerId(d->host->localPresencePeerId().toLatin1());
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	QSet<QString> alive;
	for (const auto& presence : d->host->presence(d->serviceId, d->documentId)) {
		if (!presence.visible || presence.peerId.isEmpty()) {
			continue;
		}
		if (!d->localSelfPeer.isEmpty()
			&& normalizePeerId(presence.peerId.toLatin1()) == d->localSelfPeer) {
			continue;
		}
		const QByteArray peerId = normalizePeerId(presence.peerId.toLatin1());
		if (!d->showObservers && d->host->isPeerObserver(d->serviceId, peerId)) {
			continue;
		}
		const QPointF target = d->mapPoint(presence.boardCursor);
		const auto key = presence.peerId;
		alive.insert(key);
		auto& cursor = d->cursors[key];
		if (!cursor.initialized) {
			cursor.current = target;
			cursor.target = target;
			cursor.initialized = true;
		}
		else if (cursor.target != target) {
			cursor.target = target;
			cursor.targetSetMs = now;
		}
	}
	for (auto it = d->cursors.begin(); it != d->cursors.end();) {
		if (!alive.contains(it.key())) {
			it = d->cursors.erase(it);
		}
		else {
			++it;
		}
	}
	update();
}

void CollabPresenceOverlay::paintEvent(QPaintEvent*) {
	if (!d->host) {
		return;
	}
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing, true);
	d->labelRects.clear();
	d->labelSubjects.clear();

	for (const auto& presence : d->host->presence(d->serviceId, d->documentId)) {
		if (!presence.visible || presence.peerId.isEmpty()) {
			continue;
		}
		if (!d->localSelfPeer.isEmpty()
			&& normalizePeerId(presence.peerId.toLatin1()) == d->localSelfPeer) {
			continue;
		}
		const QByteArray peerId = normalizePeerId(presence.peerId.toLatin1());
		if (!d->showObservers && d->host->isPeerObserver(d->serviceId, peerId)) {
			continue;
		}
		const auto cursor = d->cursors.constFind(presence.peerId);
		if (cursor == d->cursors.constEnd()) {
			continue;
		}
		const QPointF point = cursor.value().current;
		const QColor color = d->colorFor(presence);
		const QString subject = d->subjectFor(presence);
		const QString name = d->displayName(presence);

		QPainterPath pointer;
		pointer.moveTo(point);
		pointer.lineTo(point + QPointF(0.0, 14.0));
		pointer.lineTo(point + QPointF(4.0, 10.0));
		pointer.lineTo(point + QPointF(9.0, 14.0));
		pointer.closeSubpath();
		painter.fillPath(pointer, color);
		painter.setPen(QPen(QColor(0, 0, 0, 160), 1.0));
		painter.drawPath(pointer);

		const QFontMetrics metrics(painter.font());
		const QSize textSize = metrics.size(Qt::TextSingleLine, name);
		const QRectF label(point + QPointF(10.0, 12.0),
			QSizeF(textSize.width() + 12.0, textSize.height() + 6.0));
		painter.setPen(Qt::NoPen);
		painter.setBrush(QColor(20, 24, 32, 220));
		painter.drawRoundedRect(label, 4.0, 4.0);
		painter.setPen(color);
		painter.drawText(label, Qt::AlignCenter, name);

		d->labelRects.insert(presence.peerId, label);
		d->labelSubjects.insert(presence.peerId, subject);
	}
}

void CollabPresenceOverlay::mousePressEvent(QMouseEvent* event) {
	const QPointF point = event->position();
	for (auto it = d->labelRects.constBegin(); it != d->labelRects.constEnd(); ++it) {
		if (!it.value().contains(point)) {
			continue;
		}
		const QString subject = d->labelSubjects.value(it.key());
		if (subject.isEmpty()) {
			return;
		}
		const QString current = d->names ? d->names->alias(subject) : QString();
		bool accepted = false;
		const QString alias = QInputDialog::getText(this,
			QStringLiteral("Локальное имя"), QStringLiteral("Как называть участника:"),
			QLineEdit::Normal, current, &accepted);
		if (!accepted || !d->names) {
			return;
		}
		QString error;
		if (!d->names->setAlias(subject, alias, &error)) {
			emit statusMessage(QStringLiteral("Локальное имя не сохранено: %1").arg(error),
				true);
			return;
		}
		emit statusMessage(QStringLiteral("Локальное имя сохранено."), false);
		refresh();
		return;
	}
	QWidget::mousePressEvent(event);
}
