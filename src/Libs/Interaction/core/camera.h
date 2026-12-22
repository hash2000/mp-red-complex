#pragma once
#include "Libs/Interaction/core/ray.h"

namespace Interaction {

/// Непрозрачная база камеры вида. Ядро Interaction не знает ни проекции, ни
/// матриц: конкретный вид строит луч сам (ViewConnector::pickRequest) и кладёт
/// указатель на свою камеру в InputState. Инструмент, которому нужны
/// прикладные данные камеры, делает dynamic_cast к типу приложения.
class Camera {
public:
	virtual ~Camera() = default;
};

/// Запрос пикинга, который вид отдаёт в ToolBox через ViewConnector.
struct PickRequest {
	Ray ray;
	const Camera* camera = nullptr;
};

} // namespace Interaction
