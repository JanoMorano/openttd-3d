/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file overlay_buffer.h Backing storage for the GUI overlay upload (W05-004). */

#ifndef WORLD3D_BACKEND_OVERLAY_BUFFER_H
#define WORLD3D_BACKEND_OVERLAY_BUFFER_H

#include "backend.h"
#include "result.h"

#include "../../core/format.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace World3D::Backend {

/**
 * The canonical upload format of the GUI overlay: premultiplied RGBA8, one
 * byte per channel, rows tightly packed at the drawable width.
 *
 * Premultiplied rather than straight alpha, because that is what a compositor
 * blends without a per-pixel divide, and because the transparent viewport
 * region then carries zeros in every channel rather than an undefined colour
 * behind a zero alpha.
 */
inline constexpr uint32_t OVERLAY_BYTES_PER_PIXEL = 4;

/** The alignment the upload path requires of the first row. */
inline constexpr size_t OVERLAY_ROW_ALIGNMENT = 16;

/**
 * Owns the bytes the GUI overlay is uploaded from.
 *
 * The buffer is sized to the physical drawable, never to the logical window:
 * the overlay is composited against the world at device pixels, and a buffer
 * sized in points would have to be resampled, which is exactly the blur the
 * classic GUI must not acquire.
 *
 * It is zero-initialised on every allocation and on every resize, so a frame
 * that draws nothing uploads a fully transparent overlay rather than whatever
 * the previous frame left behind. A resize to the size already held keeps the
 * allocation, because a window being dragged must not reallocate per frame.
 */
class OverlayBuffer {
public:
	/** The size the buffer currently holds, in device pixels. */
	uint32_t Width() const { return this->width; }
	uint32_t Height() const { return this->height; }

	/** Bytes per row; rows are tightly packed. */
	size_t Pitch() const { return static_cast<size_t>(this->width) * OVERLAY_BYTES_PER_PIXEL; }

	/** How many bytes the buffer holds. */
	size_t Size() const { return this->pixels.size(); }

	/** Whether the buffer has storage. */
	bool IsAllocated() const { return !this->pixels.empty(); }

	/** How many times storage has been allocated, and released. */
	uint64_t Allocations() const { return this->allocations; }
	uint64_t Releases() const { return this->releases; }

	/** The bytes, for the upload. */
	std::span<const uint8_t> Pixels() const { return this->pixels; }
	std::span<uint8_t> Pixels() { return this->pixels; }

	/** Whether the first row is aligned as the upload path requires. */
	bool IsAligned() const
	{
		return !this->IsAllocated() || (reinterpret_cast<uintptr_t>(this->pixels.data()) % OVERLAY_ROW_ALIGNMENT) == 0;
	}

	/**
	 * Sizes the buffer to @p extent's drawable. Returns whether the storage
	 * changed; a resize to the size already held is not a reallocation.
	 */
	Status Resize(const SurfaceExtent &extent)
	{
		if (!extent.IsValid()) return Failure(ErrorCategory::InvalidData, "an overlay buffer needs a drawable with area");
		const size_t bytes = static_cast<size_t>(extent.drawable_width) * extent.drawable_height * OVERLAY_BYTES_PER_PIXEL;
		if (bytes > MAXIMUM_BYTES) {
			return Failure(ErrorCategory::InvalidData, fmt::format("an overlay of {}x{} needs {} bytes, more than the {} the upload path admits", extent.drawable_width, extent.drawable_height, bytes, MAXIMUM_BYTES));
		}
		if (this->width == extent.drawable_width && this->height == extent.drawable_height && this->IsAllocated()) {
			/* Same size: keep the allocation and start from transparent. */
			this->Clear();
			return Status::Ok();
		}
		try {
			this->pixels.assign(bytes, 0);
		} catch (const std::bad_alloc &) {
			this->Release();
			return Failure(ErrorCategory::Unavailable, "the overlay buffer could not be allocated");
		}
		this->width = extent.drawable_width;
		this->height = extent.drawable_height;
		++this->allocations;
		return Status::Ok();
	}

	/** Returns every pixel to transparent, keeping the allocation. */
	void Clear() { std::fill(this->pixels.begin(), this->pixels.end(), static_cast<uint8_t>(0)); }

	/** Releases the storage; the buffer holds nothing afterwards. */
	void Release()
	{
		if (this->IsAllocated()) ++this->releases;
		this->pixels.clear();
		this->pixels.shrink_to_fit();
		this->width = 0;
		this->height = 0;
	}

	/** Whether every byte is zero, which is what a transparent overlay is. */
	bool IsFullyTransparent() const
	{
		for (uint8_t value : this->pixels) {
			if (value != 0) return false;
		}
		return true;
	}

private:
	/* 256 MiB: a 8192x8192 overlay, far beyond any drawable this ships for.
	 * The bound exists so a nonsense extent fails as data rather than as an
	 * allocation the machine cannot serve. */
	static constexpr size_t MAXIMUM_BYTES = 256u * 1024u * 1024u;

	std::vector<uint8_t> pixels;
	uint32_t width = 0;
	uint32_t height = 0;
	uint64_t allocations = 0;
	uint64_t releases = 0;
};

}

#endif /* WORLD3D_BACKEND_OVERLAY_BUFFER_H */
