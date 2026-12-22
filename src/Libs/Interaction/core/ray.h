#pragma once
#include <QVector3D>

namespace Interaction {

/// Луч в мировых координатах. t задаёт расстояние вдоль направления; для
/// отрицательных значений точка находится за началом луча.
struct Ray {
	QVector3D origin;
	QVector3D direction;

	QVector3D pointAt(float t) const {
		return origin + direction * t;
	}

	bool isValid() const {
		return !direction.isNull();
	}
};

} // namespace Interaction
