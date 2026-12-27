/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef VIDEO_COCOA_WORLD3D_GUI_PARALLEL_ROWS_H
#define VIDEO_COCOA_WORLD3D_GUI_PARALLEL_ROWS_H

#include <algorithm>
#include <cstddef>
#include <cstdint>
#if defined(__APPLE__)
#include <dispatch/dispatch.h>
#endif

/** Most bands a frame is split into. */
inline constexpr size_t WORLD3D_GUI_MAX_BANDS = 8;

/**
 * Run \a work(index) for every index below \a count, side by side where the system offers it.
 * The calls must not throw and must not touch each other's data.
 */
template <typename Work>
void ForEachWorld3DGuiBand(size_t count, Work &work)
{
#if defined(__APPLE__)
	if (count > 1) {
		dispatch_apply_f(count, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), &work, [](void *context, size_t index) { (*static_cast<Work *>(context))(index); });
		return;
	}
#endif
	for (size_t index = 0; index < count; ++index) work(index);
}

/** Bands worth using for \a pixels of work; small canvases stay on the calling thread. */
inline size_t World3DGuiBandCount(uint64_t pixels, uint32_t rows)
{
	return pixels < 512u * 512u ? 1 : std::min<size_t>(WORLD3D_GUI_MAX_BANDS, rows);
}

#endif
