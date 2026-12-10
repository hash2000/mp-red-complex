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
	virtual void send(const QByteArray& data) = 0;
	virtual void close() = 0;
	virtual bool isOpen() const = 0;
};
