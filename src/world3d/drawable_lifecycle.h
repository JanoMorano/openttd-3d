/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file drawable_lifecycle.h Renderer-neutral drawable lifecycle gate. */

#ifndef WORLD3D_DRAWABLE_LIFECYCLE_H
#define WORLD3D_DRAWABLE_LIFECYCLE_H

#include <cstdint>

namespace World3D {

struct DrawableLifecycleExtent {
	uint32_t width = 0;
	uint32_t height = 0;
};

struct DrawableLifecycleFrame {
	DrawableLifecycleExtent drawable;
	uint64_t generation = 0;
	bool render_allowed = false;
};

/** Zero-sized drawables are explicit non-rendering observations. */
class DrawableLifecycleGate {
public:
	DrawableLifecycleFrame Observe(DrawableLifecycleExtent drawable);
	uint32_t SkippedZeroDrawables() const { return skipped_zero_drawables_; }

private:
	DrawableLifecycleExtent last_nonzero_;
	uint64_t generation_ = 0;
	uint32_t skipped_zero_drawables_ = 0;
	bool zero_since_last_nonzero_ = false;
};

} // namespace World3D

#endif /* WORLD3D_DRAWABLE_LIFECYCLE_H */
