#pragma once
#include <memory>

using TreeNodeStatePtr = std::shared_ptr<class TreeNodeState>;

class TreeNodeState {
public:
	bool dummy() const;
	void setDummy(bool set);
	bool temporary() const;
	void setTemporary(bool set);
	bool needFetchChildren() const;
	void setNeedFetchChildren(bool set);

public:
	bool _isDummy = false;
	bool _isTemporary = false;
	bool _needFetchChildren = false;
};
