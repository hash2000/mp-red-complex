#pragma once
#include <QString>
#include <QByteArray>
#include <QWidget>

#include <memory>

class CollabHostService;

/// Серверная гостевая комната: подключения, ожидающие решения.
class CollabGuestRoomWidget final : public QWidget {
	Q_OBJECT

public:
	explicit CollabGuestRoomWidget(CollabHostService* host,
		QWidget* parent = nullptr);
	~CollabGuestRoomWidget() override;

public slots:
	void refresh();

signals:
	void statusMessage(const QString& message, bool error);

private:
	void approve(const QByteArray& peerHex);
	void denyPeer(const QByteArray& peerHex);

	class Private;
	std::unique_ptr<Private> d;
};
