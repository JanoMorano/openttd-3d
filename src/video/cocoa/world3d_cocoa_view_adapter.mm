#include "world3d_platform.h"

#include "world3d_cocoa_view_adapter.h"

bool World3DCocoaViewAdapter::Bind(void *new_view)
{
	if (!World3DIsMainThread() || new_view == nullptr || this->view != nullptr) return false;
	this->view = new_view;
	++this->generation;
	return true;
}

World3DCocoaViewAdapter::Handle World3DCocoaViewAdapter::GetHandle() const
{
	if (!World3DIsMainThread()) return {};
	return {this->view, this->generation};
}

bool World3DCocoaViewAdapter::Probe(const Handle &handle) const
{
	return World3DIsMainThread() && handle.view != nullptr && handle.view == this->view && handle.generation == this->generation;
}

bool World3DCocoaViewAdapter::Invalidate()
{
	if (!World3DIsMainThread()) return false;
	this->view = nullptr;
	++this->generation;
	return true;
}

World3DCocoaViewAdapter &GetWorld3DCocoaViewAdapter()
{
	static World3DCocoaViewAdapter adapter;
	return adapter;
}
