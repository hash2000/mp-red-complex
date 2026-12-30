#pragma once
#include <QString>
#include <QWidget>

#include <memory>

class CollabHostService;

/// Редактор одного сервиса: параметры, документы и состояние.
class CollabServiceWidget final : public QWidget {
	Q_OBJECT

public:
	explicit CollabServiceWidget(CollabHostService* host, const QString& serviceId,
		QWidget* parent = nullptr);
	~CollabServiceWidget() override;

	QString serviceId() const;

public slots:
	void refresh();

signals:
	void statusMessage(const QString& message, bool error);
	void openSharedDocumentRequested(const QString& serviceId,
		const QString& documentId);
	void openGuestRoomRequested(const QString& serviceId);
	void openAuditRequested(const QString& serviceId);
	void openInvitesRequested(const QString& serviceId);

private:
	bool save();
	void onPortModeChanged();
	void refreshAuthoritySection();
	void refreshMembers();
	void loadRights();
	void applyRights();
	void cancelRights();
	void updateDescription(const QString& key);

	class Private;
	std::unique_ptr<Private> d;
};
