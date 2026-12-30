#pragma once
#include "Libs/Net/i_peer_transport.h"
#include "Libs/Net/i_peer_transport_listener.h"
#include "Libs/Net/nat/nat_port_mapper.h"
#include "Libs/Net/nat/stun_client.h"

#include <QObject>
#include <QString>
#include <QVector>

#include <functional>
#include <memory>
#include <optional>

class CommandContext;
class ICollabCrypto;
class UsersService;

struct P2PSignalMessage {
	PeerId from;
	PeerId to;
	int ttl = 3;
	QByteArray data;
};

namespace P2PSignalEnvelope {

QByteArray encode(const P2PSignalMessage& message);
std::optional<P2PSignalMessage> decode(const QByteArray& payload,
	QString* error = nullptr);

} // namespace P2PSignalEnvelope

/// Сетевой режим узла: единственный транспорт на процесс, выключатель
/// `collab.enabled`, обнаружение пиров и доставка сообщений сервисам.
///
/// Транспорт создаётся при включении и останавливается при выключении.
/// Сохранённое `collab.enabled = true` из профиля не поднимает сеть само:
/// при создании службы режим сбрасывается в «выключено».
class CollabNetworkService final : public QObject, public IPeerTransportListener {
	Q_OBJECT
public:
	using TransportFactory = std::function<std::unique_ptr<IPeerTransport>()>;
	using ConfigFactory = std::function<bool(TransportConfig&, QString* error)>;

	explicit CollabNetworkService(UsersService* users,
		std::shared_ptr<CommandContext> globalContext, QObject* parent = nullptr);
	/// Тестовый/сервисный вход: свои транспорт и способ собрать конфигурацию.
	CollabNetworkService(std::shared_ptr<CommandContext> globalContext,
		TransportFactory transportFactory, ConfigFactory configFactory,
		std::shared_ptr<ICollabCrypto> crypto = nullptr,
		QObject* parent = nullptr);
	~CollabNetworkService() override;

	bool isNetworkEnabled() const;
	bool isRunning() const;
	/// Активный транспорт: "gns", "tcp", "loopback", "other" или "none".
	QString transportKind() const;
	bool isGnsTransportActive() const;
	static bool isGnsCompiledIn();
	static QString defaultTransportKind();
	bool isE2EEnabled() const;
	void setGroupKeyAuthority(bool enabled);
	bool isGroupKeyAuthority() const;
	quint64 groupEpoch() const;
	bool hasGroupRoomKey() const;
	/// Внутренний групповой кадр с привязкой origin в AEAD AAD (для relay-tree).
	QByteArray sealGroupForOrigin(ChannelId channel, const QByteArray& originPeerId,
		const QByteArray& payload);
	std::optional<QByteArray> openRelayedGroup(ChannelId channel,
		const QByteArray& originPeerId, const QByteArray& sealed);
	std::shared_ptr<CommandContext> globalContext() const;
	quint16 localPort() const;
	PeerId localPeerId() const;
	QVector<PeerInfo> discoveredPeers() const;
	QVector<PeerSessionInfo> peers() const;
	TransportStats transportStats() const;
	int relayedSessionCount() const;
	/// Сырой канал без app-level E2E. Для сообщений Collab использовать `send`.
	IPeerChannel* channel(const PeerId& peer, ChannelId id);
	/// Отправка с app-level E2E: запечатывает payload для конкретного пира.
	bool send(const PeerId& peer, ChannelId channel, const QByteArray& payload,
		QString* error = nullptr);

	bool setEnabled(bool enabled, QString* error = nullptr);
	bool setListenPort(quint16 port, QString* error = nullptr);
	void setRoomPassword(const QString& password);
	bool isDiscoveryEnabled() const;
	bool setDiscoveryEnabled(bool enabled, QString* error = nullptr);

	/// Интернет-доступ к серверу из-за NAT (collab.natMode: off|auto).
	QString natMode() const;
	bool setNatMode(const QString& mode, QString* error = nullptr);
	void refreshNatMapping();
	NatMappingInfo natMapping() const;
	QString natStatusText() const;
	QString externalEndpointText() const;
	StunObservation stunObservation() const;
	/// Внешний host:port вручную (collab.externalAddress); пустая строка сбрасывает.
	QString manualExternalAddress() const;
	bool setManualExternalAddress(const QString& hostPort, QString* error = nullptr);

	/// P2P по peerId через ICE custom signaling (сообщения идут через
	/// установленные сессии/общий пир или ручной код RCSI1).
	bool connectP2P(const QString& peerIdHex, QString* error = nullptr);

	/// Режим ручного обмена сигнальными кодами RCSI1 без канала встречи.
	void setManualSignalingEnabled(bool enabled);
	bool isManualSignalingEnabled() const;
	QString takeManualSignalCode();
	bool acceptManualSignalCode(const QString& code, QString* error = nullptr);
	/// Подключение к конкретному пиру по PeerInfo (использует пароль узла,
	/// если password пуст); нужен при переподключении к новому ведущему.
	bool connectToPeer(const PeerInfo& peer, const QString& password = {},
		QString* error = nullptr);
	/// Подпись транскрипта ключом текущего транспорта (пусто, если сеть выключена).
	QByteArray signTranscriptData(const QByteArray& data) const;
	IdentityCard localIdentityCard() const;
	bool connectTo(const QHostAddress& address, quint16 port,
		const QString& password = {}, QString* error = nullptr);
	bool connectTo(const QString& address, const QString& password = {},
		QString* error = nullptr);
	void disconnectPeer(const PeerId& peer,
		DisconnectReason reason = DisconnectReason::LocalRequest);
	void disconnectAll();
	void refreshPeers();

	// IPeerTransportListener
	void onPeerDiscovered(const PeerInfo& peer) override;
	void onPeerLost(const PeerId& peer) override;
	void onPeerConnected(const PeerSessionInfo& session) override;
	void onPeerDisconnected(const PeerId& peer, DisconnectReason reason) override;
	void onChannelOpened(const PeerId& peer, const ChannelSpec& channel) override;
	void onMessage(const PeerId& peer, ChannelId channel,
		const QByteArray& payload) override;
	void onTransportError(const QString& context, const QString& message) override;

signals:
	void statusChanged();
	void peersChanged();
	void natStatusChanged();
	void errorOccurred(const QString& message);
	void peerDiscovered(const PeerInfo& peer);
	void peerLost(const PeerId& peer);
	void peerConnected(const PeerSessionInfo& session);
	void peerDisconnected(const PeerId& peer, DisconnectReason reason);
	void channelOpened(const PeerId& peer, const ChannelSpec& channel);
	void messageReceived(const PeerId& peer, ChannelId channel,
		const QByteArray& payload);
	void transportError(const QString& context, const QString& message);
	void connectionLog(const QString& message);

private:
	class Private;
	std::unique_ptr<Private> d;
};
