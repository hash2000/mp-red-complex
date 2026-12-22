#include "Libs/Interaction/tools/tool.h"

namespace Interaction {

Tool::Tool(bool initiallyActive, QObject* parent)
	: QObject(parent)
	, _initiallyActive(initiallyActive)
	, _active(initiallyActive) {
}

Tool::~Tool() = default;

bool Tool::activate() {
	if (_active) {
		return false;
	}

	if (!doActivate()) {
		return false;
	}

	_active = true;
	emit toolActivated(this);
	return true;
}

bool Tool::deactivate() {
	if (!_active) {
		return false;
	}

	if (!doDeactivate()) {
		return false;
	}

	_active = false;
	emit toolDeactivated(this);
	return true;
}

void Tool::refreshViews() {
	emit refreshViewsRequested();
}

bool Tool::ownsSelection() const {
	return false;
}

bool Tool::doActivate() {
	return true;
}

bool Tool::doDeactivate() {
	return true;
}

} // namespace Interaction
