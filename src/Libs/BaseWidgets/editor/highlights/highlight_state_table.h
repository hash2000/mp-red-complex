#pragma once
#include <vector>

/// Таблица состояний сложного обработчика подсветки.
///
/// И QSyntaxHighlighter, и paged-редактор хранят состояние строки как `int`,
/// поэтому структура состояния получает целый токен. Токен 0 всегда
/// соответствует начальному состоянию. Таблица общая для всех документов
/// и не растёт на каждой строке: новых токенов столько, сколько разных
/// состояний (например, языков внутри блоков кода).
template <typename State>
class HighlightStateTable {
public:
	int tokenFor(const State& state) const {
		for (size_t index = 0; index < states.size(); index++) {
			if (states[index] == state) {
				return static_cast<int>(index);
			}
		}

		states.push_back(state);
		return static_cast<int>(states.size() - 1);
	}

	const State& stateFor(int token) const {
		if (token < 0 || token >= static_cast<int>(states.size())) {
			return states.front();
		}

		return states[static_cast<size_t>(token)];
	}

private:
	mutable std::vector<State> states{ State() };
};
