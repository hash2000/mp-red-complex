#pragma once
#include <QString>
#include <QByteArray>
#include <QWidget>

#include <memory>

class CollabHostService;

/// Гостевая комната сервиса: режим доверия, очередь и приглашения.
class CollabGuestRoomWidget final : public QWidget {
	Q_OBJECT

public:
	explicit CollabGuestRoomWidget(CollabHostService* host,
		const QString& serviceId, QWidget* parent = nullptr);
	~CollabGuestRoomWidget() override;

public slots:
	void refresh();

signals:
	void statusMessage(const QString& message, bool error);

private:
	void approve(const QByteArray& peerHex);
	void denyPeer(const QByteArray& peerHex);
	void createInvite();

	class Private;
	std::unique_ptr<Private> d;
};
