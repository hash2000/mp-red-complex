#pragma once

#include <QByteArray>
#include <QHostAddress>
#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>

struct StunObservation {
	bool valid = false;
	QHostAddress address;
	quint16 port = 0;
	QString server;
	QString error;
};

namespace StunCodec {

QByteArray buildBindingRequest(const QByteArray& transactionId);
bool parseBindingResponse(const QByteArray& datagram,
	const QByteArray& transactionId, QHostAddress* address, quint16* port);

} // namespace StunCodec

class StunClient final : public QObject {
	Q_OBJECT

public:
	explicit StunClient(QObject* parent = nullptr);
	~StunClient() override;

	void start(const QStringList& servers, int timeoutMs = 4000);
	void stop();
	StunObservation observation() const;

signals:
	void observationChanged();

private:
	class Private;
	std::unique_ptr<Private> d;
};
