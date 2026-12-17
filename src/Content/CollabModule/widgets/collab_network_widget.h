#pragma once
#include <QString>
#include <QWidget>

#include <memory>

class CollabNetworkService;

/// Виджет документа «Сеть»: выключатель, состояние узла и список соседей.
class CollabNetworkWidget final : public QWidget {
	Q_OBJECT

public:
	explicit CollabNetworkWidget(CollabNetworkService* service,
		QWidget* parent = nullptr);
	~CollabNetworkWidget() override;

	CollabNetworkService* service() const;

public slots:
	void refresh();

signals:
	void statusMessage(const QString& message, bool error);
	void openServicesRequested();
	void openLobbyRequested();

private:
	class Private;
	std::unique_ptr<Private> d;
};
