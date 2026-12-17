#pragma once
#include "Libs/Net/net_types.h"

#include <QString>
#include <QWidget>

#include <memory>

class CollabHostService;

/// «Коридор»: общий список комнат сервера, доступный всем участникам.
class CollabLobbyWidget final : public QWidget {
	Q_OBJECT

public:
	explicit CollabLobbyWidget(CollabHostService* host, QWidget* parent = nullptr);
	~CollabLobbyWidget() override;

public slots:
	void refresh();

signals:
	void statusMessage(const QString& message, bool error);
	void enterServiceRequested(const QString& serviceId,
		const QString& documentId, const QString& documentClass,
		const PeerId& hostPeer);

private:
	void showParticipants(const QStringList& names);
	void enter(const QString& serviceId, const QString& documentId,
		const QString& documentClass, const PeerId& hostPeer);

	class Private;
	std::unique_ptr<Private> d;
};
