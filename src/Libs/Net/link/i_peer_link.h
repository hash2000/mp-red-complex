#pragma once
#include <QByteArray>

class IPeerLinkReceiver {
public:
	virtual ~IPeerLinkReceiver() = default;

	virtual void onLinkData(const QByteArray& data) = 0;
	virtual void onLinkClosed() = 0;
};

/// Абстракция канала передачи байт: loopback в тестах, GNS в приложении.
class IPeerLink {
public:
	virtual ~IPeerLink() = default;

	virtual void setReceiver(IPeerLinkReceiver* receiver) = 0;
	/// Поставить кадр в очередь на отправку; false — очередь/канал не приняли
	/// кадр (например, Backpressure), а не «отправлено молча с потерей».
	virtual bool send(const QByteArray& data) = 0;
	virtual void close() = 0;
	virtual bool isOpen() const = 0;
};
