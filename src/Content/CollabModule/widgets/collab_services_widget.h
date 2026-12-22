#pragma once
#include <QString>
#include <QWidget>

#include <memory>

class CollabHostService;

/// Список сервисов узла и действия над выбранным.
class CollabServicesWidget final : public QWidget {
	Q_OBJECT

public:
	explicit CollabServicesWidget(CollabHostService* host,
		QWidget* parent = nullptr);
	~CollabServicesWidget() override;

	CollabHostService* host() const;

public slots:
	void refresh();

signals:
	void statusMessage(const QString& message, bool error);
	void openServiceRequested(const QString& serviceId);
	void openLobbyRequested();
	void openGuestRoomRequested();

private:
	void createService();
	void setSelectedEnabled(bool enabled);
	void removeSelected();
	void openSelected();
	QString selectedId() const;

	class Private;
	std::unique_ptr<Private> d;
};
