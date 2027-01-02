#include "Libs/EngineAbstractions/scripting/system_options/system_option.h"

int SystemOption::clampInt(int value) const {
	if (minimum && value < *minimum) {
		value = *minimum;
	}
	if (maximum && value > *maximum) {
		value = *maximum;
	}
	return value;
}
