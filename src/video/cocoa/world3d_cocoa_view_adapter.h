/* Borrowed Cocoa view seam for the optional World3D engine. */
#ifndef WORLD3D_COCOA_VIEW_ADAPTER_H
#define WORLD3D_COCOA_VIEW_ADAPTER_H

#include <cstdint>

class World3DCocoaViewAdapter {
public:
	struct Handle {
		void *view = nullptr;
		uint64_t generation = 0;
	};

	bool Bind(void *view);
	Handle GetHandle() const;
	bool Probe(const Handle &handle) const;
	bool Invalidate();

private:
	void *view = nullptr; // Borrowed only; VideoDriver_Cocoa owns and releases the native host view.
	uint64_t generation = 0;
};

World3DCocoaViewAdapter &GetWorld3DCocoaViewAdapter();

#endif
