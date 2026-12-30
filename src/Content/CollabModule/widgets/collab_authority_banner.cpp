#include "Content/CollabModule/widgets/collab_authority_banner.h"
#include "Content/CollabModule/services/collab_host_service.h"
#include "Content/CollabModule/services/collab_names_service.h"

#include <QSizePolicy>

CollabAuthorityBanner::CollabAuthorityBanner(CollabHostService* host,
	const QString& serviceId, QWidget* parent)
	: QLabel(parent)
	, host(host)
	, serviceId(serviceId) {
	setObjectName(QStringLiteral("CollabAuthorityBanner"));
	setWordWrap(true);
	setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
	setMinimumWidth(0);
	setStyleSheet(QStringLiteral(
		"QLabel#CollabAuthorityBanner { padding: 6px 10px; border-radius: 4px;"
		" background-color: rgba(209, 154, 102, 36); }"));
	hide();
	if (host) {
		connect(host, &CollabHostService::authorityChanged, this,
			[this](const QString& changedService) {
				if (changedService == this->serviceId) {
					refreshBanner();
				}
			});
		connect(host, &CollabHostService::servicesChanged, this,
			&CollabAuthorityBanner::refreshBanner);
	}
	refreshBanner();
}

void CollabAuthorityBanner::refreshBanner() {
	if (!host || serviceId.isEmpty()) {
		hide();
		return;
	}
	const auto state = host->authority(serviceId);
	if (!state.has_value()) {
		hide();
		return;
	}
	const bool localLeader = host->isServiceHostedLocally(serviceId);
	const bool handbackPending = !host->pendingHandbackInfo(serviceId).isEmpty();
	if (localLeader && state->status() == AuthorityStatus::Running && !handbackPending) {
		hide();
		return;
	}

	QString text;
	const QString status = authorityStatusName(state->status());
	const QString reason = state->reason();
	if (status == QLatin1String("no-leader")) {
		text = reason == QLatin1String("no-quorum")
			? QStringLiteral("Нет ведущего и кворума — режим только чтения. Для выборов нужно строгое большинство узлов (в 2-узловой паре доступен только ручной promote).")
			: QStringLiteral("Нет ведущего — режим только чтения, идут выборы… (эпоха %1)")
				.arg(state->epoch());
	}
	else if (status == QLatin1String("degraded")) {
		text = (reason.contains(QLatin1Char(' ')) || reason.isEmpty())
			? (reason.isEmpty() ? QStringLiteral("Ведущий недоступен — только чтение.") : reason)
			: QStringLiteral("Ведущий недоступен — только чтение.");
	}
	else if (status == QLatin1String("standby")) {
		if (reason == QLatin1String("transfer")) {
			text = QStringLiteral("Полномочия переданы новому ведущему (эпоха %1) — этот узел стал репликой.")
				.arg(state->epoch());
		}
		else if (reason == QLatin1String("handback")) {
			text = QStringLiteral("Управление возвращено владельцу (эпоха %1).").arg(state->epoch());
		}
	}
	if (text.isEmpty() && status == QLatin1String("running")) {
		QString leaderName;
		const PeerId leaderPeer = state->leader().toLatin1();
		if (host->names()) {
			leaderName = host->names()->displayNameForPeer(leaderPeer);
		}
		if (leaderName.isEmpty()) {
			leaderName = state->leader().left(8);
		}
		text = QStringLiteral("Ведущий: %1 (эпоха %2)").arg(leaderName).arg(state->epoch());
	}
	if (handbackPending && localLeader) {
		text += text.isEmpty() ? QString() : QStringLiteral(" ");
		text += QStringLiteral("Запрошен возврат владельца — подтвердите в документе «Сервис» или командой collab-authority action=handback, service=%1, accept=true|false.")
			.arg(serviceId);
	}
	setText(text);
	setVisible(!text.isEmpty());
}
