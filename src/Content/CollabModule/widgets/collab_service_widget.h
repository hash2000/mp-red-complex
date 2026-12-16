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

private:
	void save();
	void onPortModeChanged();
	void openAccessEditor();
	void openAudit();
	void refreshPresence();
	void refreshGuests();
	void refreshChat();
	void sendChat();
	void renameSelectedParticipant();
	void approveSelectedGuest();
	void denySelectedGuest();

	class Private;
	std::unique_ptr<Private> d;
};
