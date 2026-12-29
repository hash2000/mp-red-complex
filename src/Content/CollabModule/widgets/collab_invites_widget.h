#pragma once

#include "Libs/Collab/access/service_role.h"

#include <QString>
#include <QWidget>

#include <memory>

class CollabHostService;

/// Таблица выданных приглашений с их статусами и действиями над ними.
class CollabInvitesWidget final : public QWidget {
	Q_OBJECT

public:
	explicit CollabInvitesWidget(CollabHostService* host,
		QWidget* parent = nullptr);
	~CollabInvitesWidget() override;

	void refresh();
	void setServiceFilter(const QString& serviceId);
	QString serviceFilter() const;
	QString selectedJti() const;
	int rowCount() const;

	bool createInviteFor(const QString& serviceId, ServiceRole role,
		int ttlSeconds, int maxUses);
	void revokeInviteId(const QString& jti);
	void acceptInviteInput(const QString& address, const QString& token);

signals:
	void statusMessage(const QString& message, bool error);
	void openServiceRequested(const QString& serviceId);
	void serviceFilterChanged(const QString& serviceId);
	void summaryChanged(int count, int active);

private:
	void createInviteDialog();
	void acceptInviteDialog();
	void updateActionButtons();

	struct Private;
	std::unique_ptr<Private> d;
};
