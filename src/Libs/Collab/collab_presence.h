#pragma once
#include <QJsonObject>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QStringList>

/// Кадр присутствия участника в документе: курсор, выделение и видимая
/// область. В сеть не уходят имя, псевдоним и права; личность берётся из
/// сессии, а цвета и подписи — локально.
struct CollabPresence {
	QString peerId;
	QString name;
	int cursor = -1;
	QString color;
	QString doc;                ///< документ сервиса (для сервисных кадров)
	quint64 seq = 0;            ///< монотонный номер кадра
	QPointF boardCursor;        ///< курсор в координатах документа
	QStringList selection;      ///< выделенные карточки/связи
	QRectF selectionFrame;      ///< рамка выделения в координатах документа
	QRectF view;                ///< видимая область для AOI
	QString tool;               ///< выбор, связь, перо, текст
	bool visible = true;        ///< показывать ли курсор

	QJsonObject toJson() const;
	static CollabPresence fromJson(const QJsonObject& object);
};
