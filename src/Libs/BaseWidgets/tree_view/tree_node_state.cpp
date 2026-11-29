#include "Libs/BaseWidgets/tree_view/tree_node_state.h"

bool TreeNodeState::dummy() const {
	return _isDummy;
}

void TreeNodeState::setDummy(bool set) {
	_isDummy = set;
}

bool TreeNodeState::temporary() const {
	return _isTemporary;
}

void TreeNodeState::setTemporary(bool set) {
	_isTemporary = set;
}

bool TreeNodeState::needFetchChildren() const {
	return _needFetchChildren;
}

void TreeNodeState::setNeedFetchChildren(bool set) {
	_needFetchChildren = set;
}
