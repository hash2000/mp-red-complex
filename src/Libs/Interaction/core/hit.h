#pragma once
#include <QVector3D>
#include <QtGlobal>

#include <cstddef>
#include <vector>

namespace Interaction {

/// Маска типов хитов. Приложение вправе расширять набор своими константами,
/// не меняя библиотеку.
using TypeMask = quint32;

inline constexpr TypeMask kAllTypes = ~TypeMask{0};
inline constexpr TypeMask kNoTypes = 0;

enum class HitType : TypeMask {
	None = 0,
	Scene = 1u << 0,
	Handle = 1u << 1,
	Overlay = 1u << 2,
	Gizmo = 1u << 3,
};

constexpr TypeMask typeMask(HitType type) noexcept {
	return static_cast<TypeMask>(type);
}

constexpr TypeMask operator|(HitType left, HitType right) noexcept {
	return typeMask(left) | typeMask(right);
}

constexpr TypeMask operator|(TypeMask left, HitType right) noexcept {
	return left | typeMask(right);
}

constexpr TypeMask operator|(HitType left, TypeMask right) noexcept {
	return typeMask(left) | right;
}

/// Один результат попадания. Поля намеренно открыты: прикладной слой кладёт
/// сюда свои идентификаторы через userData/id, не расширяя библиотеку.
struct Hit {
	TypeMask typeMask = kNoTypes;
	double distance = 0.0;
	QVector3D hitPoint;
	/// Ошибка пикинга (например, расстояние до луча для сферы-хэндла).
	/// first(filter) сравнивает именно её, а не distance.
	double error = 0.0;
	int id = -1;
	void* userData = nullptr;
};

/// Коллекция хитов одного пикинга.
///
/// Контракт сортировки: по возрастанию distance, затем по TypeMask. При
/// равных ключах новый хит вставляется после существующих (стабильность).
/// first() выбирает лучший по error внутри фильтра; при равной error — ближний.
class PickResult {
public:
	/// Фабрика для читаемости вызывающего кода. Порядок хранения всегда
	/// byDistance; название фиксирует это как часть контракта.
	static PickResult byDistance() {
		return PickResult{};
	}

	void addHit(const Hit& hit);
	void clear();

	const Hit* first(TypeMask filter = kAllTypes) const;

	/// Удобная перегрузка для одного типа хита.
	const Hit* first(HitType filter) const {
		return first(typeMask(filter));
	}

	const std::vector<Hit>& hits() const {
		return _hits;
	}

	bool empty() const {
		return _hits.empty();
	}

	std::size_t size() const {
		return _hits.size();
	}

private:
	std::vector<Hit> _hits;
};

} // namespace Interaction
