#pragma once
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QWidget>

#include <functional>
#include <memory>

class CollabHostService;
class CollabNamesService;
class QMouseEvent;
class QPaintEvent;

/// Слой удалённых курсоров поверх доски: подписи, плавное перемещение и
/// локальное переименование по щелчку на подписи.
class CollabPresenceOverlay final : public QWidget {
	Q_OBJECT

public:
	explicit CollabPresenceOverlay(CollabHostService* host,
		CollabNamesService* names, const QString& serviceId,
		const QString& documentId, QWidget* parent = nullptr);
	~CollabPresenceOverlay() override;

	/// Перевод координат документа в координаты виджета.
	void setTransform(std::function<QPointF(const QPointF&)> transform);
	void setShowObservers(bool show);
	QString serviceId() const;
	QString documentId() const;

public slots:
	void refresh();

signals:
	void statusMessage(const QString& message, bool error);

protected:
	void paintEvent(QPaintEvent* event) override;
	void mousePressEvent(QMouseEvent* event) override;

private:
	class Private;
	std::unique_ptr<Private> d;
};
