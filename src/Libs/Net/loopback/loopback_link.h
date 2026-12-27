#pragma once
#include "Libs/Net/link/i_peer_link.h"

#include <QObject>
#include <QPointer>

class LoopbackLink;

/// Пара связанных in-memory линков. Данные доставляются через event loop,
/// поэтому поведение похоже на настоящую сеть, а тесты не блокируются.
class LoopbackLink final : public QObject, public IPeerLink {
public:
	explicit LoopbackLink(QObject* parent = nullptr);
	~LoopbackLink() override;

	void connectTo(LoopbackLink* other);

	void setReceiver(IPeerLinkReceiver* receiver) override;
	SendStatus send(const QByteArray& data,
		Reliability reliability = Reliability::ReliableOrdered) override;
	void close() override;
	bool isOpen() const override;
	qint64 pendingBytes() const override { return 0; }

private:
	void deliver(const QByteArray& data);
	void notifyClosed();

	LoopbackLink* peer = nullptr;
	IPeerLinkReceiver* receiver = nullptr;
	bool open = true;
};
