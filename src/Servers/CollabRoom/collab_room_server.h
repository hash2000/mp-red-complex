#pragma once

#include "Libs/Collab/room/collab_room_core.h"

#include <QObject>
#include <QStringList>

#include <memory>

/// Headless-сервер комнат: GnsPeerTransport + CollabE2ESession +
/// CollabRoomCore + SQLCipher-хранилище. Не использует Qt Widgets и профиль.
class CollabRoomServer : public QObject {
	Q_OBJECT

public:
	struct Options {
		QString name = QStringLiteral("CollabRoom");
		quint16 port = 0;
		bool discovery = false;
		bool upnp = false;
		int maxPeers = 64;
		int maxParticipants = 128;
		QString dataDir;
		QString keyFile;
		QString dbKeyFile;
		QString dbKeyHex;
		QString configFile;
		QString importFile;
		QString roomPasswordFile;
	};

	explicit CollabRoomServer(const Options& options, QObject* parent = nullptr);
	~CollabRoomServer() override;

	bool start(QString* error = nullptr);
	void stop();
	bool isRunning() const;
	quint16 localPort() const;
	QByteArray localPeerIdHex() const;

	QString execCommand(const QString& commandLine, QString* reply = nullptr);
	QString statusJson() const;

signals:
	void quitRequested();

private:
	struct Private;
	std::unique_ptr<Private> d;
};
