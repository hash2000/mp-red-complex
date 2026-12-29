#pragma once
#include <QString>
#include <QWidget>

#include <memory>

class CollabNetworkService;
class CollabHostService;

/// Виджет документа «Сеть»: выключатель, состояние узла и список соседей.
class CollabNetworkWidget final : public QWidget {
	Q_OBJECT

public:
	explicit CollabNetworkWidget(CollabNetworkService* service,
		CollabHostService* host = nullptr, QWidget* parent = nullptr);
	~CollabNetworkWidget() override;

	CollabNetworkService* service() const;

public slots:
	void refresh();

signals:
	void statusMessage(const QString& message, bool error);
	void openServicesRequested();
	void openLobbyRequested();
	void openGuestRoomRequested();
	void openAuditRequested();
	void openInvitesRequested();
	void openDevToolsRequested();

private:
	void refreshPeers();
	void connectSelectedPeer();
	void updateLobbyButton();

	class Private;
	std::unique_ptr<Private> d;
};
