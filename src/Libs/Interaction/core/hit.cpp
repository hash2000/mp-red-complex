#include "Libs/Interaction/core/hit.h"

#include <algorithm>

namespace Interaction {

void PickResult::addHit(const Hit& hit) {
	// Стабильная вставка: при равных (distance, typeMask) новый хит идёт
	// после уже добавленных.
	const auto position = std::upper_bound(
		_hits.begin(),
		_hits.end(),
		hit,
		[](const Hit& left, const Hit& right) {
			if (left.distance != right.distance) {
				return left.distance < right.distance;
			}
			return left.typeMask < right.typeMask;
		});

	_hits.insert(position, hit);
}

void PickResult::clear() {
	_hits.clear();
}

const Hit* PickResult::first(TypeMask filter) const {
	const Hit* best = nullptr;
	for (const Hit& hit : _hits) {
		if ((hit.typeMask & filter) == 0) {
			continue;
		}

		if (!best) {
			best = &hit;
			continue;
		}

		if (hit.error < best->error) {
			best = &hit;
			continue;
		}

		if (hit.error == best->error) {
			if (hit.distance < best->distance) {
				best = &hit;
			}
			else if (hit.distance == best->distance && hit.typeMask < best->typeMask) {
				best = &hit;
			}
		}
	}

	return best;
}

} // namespace Interaction
