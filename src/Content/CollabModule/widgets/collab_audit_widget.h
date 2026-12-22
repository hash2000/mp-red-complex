#pragma once
#include <QString>
#include <QWidget>

#include <memory>

class CollabHostService;

/// Отдельный документ журнала аудита сервиса.
class CollabAuditWidget final : public QWidget {
	Q_OBJECT

public:
	explicit CollabAuditWidget(CollabHostService* host, const QString& serviceId,
		QWidget* parent = nullptr);
	~CollabAuditWidget() override;

public slots:
	void refresh();

private:
	class Private;
	std::unique_ptr<Private> d;
};
