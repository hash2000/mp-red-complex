#include "Libs/Net/loopback/loopback_link.h"

#include <QTimer>

LoopbackLink::LoopbackLink(QObject* parent)
	: QObject(parent) {
}

LoopbackLink::~LoopbackLink() {
	// Второй конец пары мог быть уничтожен раньше: обнуляем его ссылку,
	// иначе QPointer в send()/close() построится по висячему указателю.
	if (peer && peer->peer == this) {
		peer->peer = nullptr;
	}
}

void LoopbackLink::connectTo(LoopbackLink* other) {
	peer = other;
}

void LoopbackLink::setReceiver(IPeerLinkReceiver* newReceiver) {
	receiver = newReceiver;
}

SendStatus LoopbackLink::send(const QByteArray& data, Reliability reliability) {
	Q_UNUSED(reliability);
	if (!open || !peer) {
		return SendStatus::ChannelClosed;
	}

	// QPointer: если соединение разорвётся до доставки, лямбда не обратится
	// к удалённому объекту.
	QPointer<LoopbackLink> guard(peer);
	QTimer::singleShot(0, guard.data(), [guard, data] {
		if (guard) {
			guard->deliver(data);
		}
	});
	return SendStatus::Ok;
}

void LoopbackLink::close() {
	if (!open) {
		return;
	}

	open = false;
	if (peer) {
		QPointer<LoopbackLink> guard(peer);
		QTimer::singleShot(0, guard.data(), [guard] {
			if (guard) {
				guard->notifyClosed();
			}
		});
	}
}

bool LoopbackLink::isOpen() const {
	return open;
}

void LoopbackLink::deliver(const QByteArray& data) {
	if (!open || !receiver) {
		return;
	}
	receiver->onLinkData(data);
}

void LoopbackLink::notifyClosed() {
	if (!open) {
		return;
	}

	open = false;
	if (receiver) {
		receiver->onLinkClosed();
	}
}
