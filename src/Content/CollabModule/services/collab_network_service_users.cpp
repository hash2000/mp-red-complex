#include "Libs/CollabNet/collab_network_service.h"
#include "Content/CollabModule/services/users_collab_crypto.h"
#include "Content/UsersModule/services/users_service.h"
#include "Libs/Collab/collab_channels.h"
#include "Libs/Engine/scripting/command_context.h"
#include "Libs/Engine/scripting/system_options/system_option.h"
#include "Libs/Net/tcp/tcp_peer_transport.h"
#if defined(REDCOMPLEX_WITH_GNS)
#include "Libs/Net/gns/gns_peer_transport.h"
#endif

#include <QPointer>

#include <memory>
#include <utility>

namespace {

constexpr auto kAppId = "redcomplex.tools";

bool buildUserConfig(UsersService* users, TransportConfig& config, QString* error) {
  if (!users || !users->isAuthenticated() || users->currentUserHash().isEmpty()
    || !users->identityCard()) {
    if (error) {
      *error = QStringLiteral(
        "Сетевой режим доступен только в профиле пользователя;"
        " профиль default и анонимный запуск запрещены.");
    }
    return false;
  }

  config = TransportConfig{};
  config.appId = QByteArray(kAppId);
  config.displayName = users->currentDisplayName();
  config.features = CollabDefaults::defaultCollabFeatures();
  config.channels = CollabDefaults::defaultChannelSpecs();
  if (const auto card = users->identityCard()) {
    config.identity = *card;
    QPointer<UsersService> guard(users);
    config.signTranscript = [guard](const QByteArray& transcript) {
      return guard ? guard->signMessage(transcript) : QByteArray();
    };
  }
  return true;
}

QString optionName(const char* name) {
  return QString::fromLatin1(name);
}

std::unique_ptr<IPeerTransport> createConfiguredTransport(
  const std::shared_ptr<CommandContext>& context) {
  QString kind = CollabNetworkService::defaultTransportKind();
  if (context) {
    kind = context->variable(optionName(SystemOptions::kCollabTransport), kind)
      .toString().trimmed().toLower();
  }
  if (kind == QLatin1String("tcp")) {
    return std::make_unique<TcpPeerTransport>(false);
  }
#if defined(REDCOMPLEX_WITH_GNS)
  return std::make_unique<GnsPeerTransport>();
#else
  return std::make_unique<TcpPeerTransport>(false);
#endif
}

} // namespace

CollabNetworkService::CollabNetworkService(UsersService* users,
  std::shared_ptr<CommandContext> globalContext, QObject* parent)
  : CollabNetworkService(globalContext,
    [context = globalContext]() -> std::unique_ptr<IPeerTransport> {
      return createConfiguredTransport(context);
    },
    [users, context = globalContext](TransportConfig& config, QString* error) {
      if (!buildUserConfig(users, config, error)) {
        return false;
      }
      config.capabilities.insert(QStringLiteral("collab.server"),
        context ? context->variable(QStringLiteral("collab.server"), false)
          .toBool() : false);
      config.discoveryAnnounce = true;
      return true;
    },
    std::make_shared<UsersCollabCrypto>(users), parent) {
  if (users) {
    connect(users, &UsersService::loggedOut, this, [this] {
      QString error;
      if (isNetworkEnabled()) {
        setEnabled(false, &error);
      }
    });
  }
}
