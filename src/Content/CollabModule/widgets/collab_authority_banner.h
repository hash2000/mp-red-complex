#pragma once
#include <QLabel>

class CollabHostService;

/// Ненавязчивый баннер состояния авторитета сервиса поверх документа:
/// скрыт при штатной работе локального ведущего, занимает минимальную ширину.
class CollabAuthorityBanner final : public QLabel {
	Q_OBJECT

public:
	explicit CollabAuthorityBanner(CollabHostService* host,
		const QString& serviceId, QWidget* parent = nullptr);

public slots:
	void refreshBanner();

private:
	CollabHostService* host = nullptr;
	QString serviceId;
};
