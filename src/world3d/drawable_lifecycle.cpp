/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

#include "drawable_lifecycle.h"

namespace World3D {

DrawableLifecycleFrame DrawableLifecycleGate::Observe(DrawableLifecycleExtent drawable)
{
	if (drawable.width == 0 || drawable.height == 0) {
		++skipped_zero_drawables_;
		zero_since_last_nonzero_ = true;
		return {drawable, generation_, false};
	}
	if (zero_since_last_nonzero_ || drawable.width != last_nonzero_.width || drawable.height != last_nonzero_.height) {
		last_nonzero_ = drawable;
		++generation_;
		zero_since_last_nonzero_ = false;
	}
	return {drawable, generation_, true};
}

} // namespace World3D
