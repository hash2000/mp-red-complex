#pragma once

namespace Interaction {

/// Контекст кадра/вида. Библиотека не знает, что внутри: приложение наследует
/// RenderContext и кладёт туда камеру, настройки темы, буферы и т. п.
class RenderContext {
public:
	virtual ~RenderContext() = default;
};

/// Батч отрисовки. Инструменты складывают в него команды, приложение выполняет
/// их после обхода всей цепочки.
class RenderBatch {
public:
	virtual ~RenderBatch() = default;
};

} // namespace Interaction
