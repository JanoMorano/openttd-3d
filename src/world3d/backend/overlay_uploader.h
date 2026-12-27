/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file overlay_uploader.h Uploading only the GUI regions that changed (W05-006). */

#ifndef WORLD3D_BACKEND_OVERLAY_UPLOADER_H
#define WORLD3D_BACKEND_OVERLAY_UPLOADER_H

#include "overlay_buffer.h"
#include "palette_overlay.h"
#include "result.h"

#include "../../core/format.hpp"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace World3D::Backend {

/**
 * How many separate regions one frame may upload before they are collapsed
 * into their bounding box.
 *
 * The bound is not about bytes; it is about calls. Each region costs a texture
 * upload with its own fixed overhead, and past a dozen or so of them the
 * overhead of the calls exceeds what uploading the box between them would have
 * cost. Collapsing keeps the per-frame work bounded whatever the GUI does.
 */
inline constexpr size_t MAX_UPLOAD_REGIONS = 16;

/** What one frame uploads. */
struct UploadPlan {
	std::vector<OverlayRect> regions; ///< Disjoint, in no particular order.
	bool full = false; ///< Whether this plan covers the whole overlay.
	uint64_t bytes = 0; ///< The payload, counting only the pixels inside the regions.

	bool IsEmpty() const { return this->regions.empty(); }
};

/** Where @p row of @p region starts in @p buffer, in bytes. */
inline size_t OverlayRowOffset(const OverlayBuffer &buffer, const OverlayRect &region, int32_t row)
{
	return static_cast<size_t>(region.top + row) * buffer.Pitch() + static_cast<size_t>(region.left) * OVERLAY_BYTES_PER_PIXEL;
}

/** How many bytes one row of @p region carries. */
inline size_t OverlayRowBytes(const OverlayRect &region)
{
	return static_cast<size_t>(region.width) * OVERLAY_BYTES_PER_PIXEL;
}

/**
 * Collects the regions of the overlay that changed and turns them into one
 * frame's uploads.
 *
 * A GUI that did not change uploads nothing at all: OpenTTD marks the parts of
 * the screen it redrew, and a frame with no marks has no payload. That is the
 * point of the class — the overlay is the size of the window, and re-uploading
 * it every frame would spend the whole GUI budget on pixels that did not move.
 *
 * Regions that overlap or touch are merged, so no pixel is uploaded twice in a
 * frame and every merged region is uploaded exactly once.
 *
 * A resize, or entering the mode, demands a full upload: the texture behind the
 * overlay is new, and nothing on it can be assumed to hold what the previous
 * one did. A full upload discards the dirty list rather than adding to it.
 */
class OverlayUploader {
public:
	/** Sizes the uploader to the overlay, and demands a full upload. */
	Status Resize(uint32_t width, uint32_t height)
	{
		if (width == 0 || height == 0) return Failure(ErrorCategory::InvalidData, "an overlay uploader needs an area");
		this->width = width;
		this->height = height;
		this->dirty.clear();
		this->full = true;
		return Status::Ok();
	}

	/** Demands that the next frame upload everything, e.g. on entering the mode. */
	void RequireFullUpload() { this->full = true; this->dirty.clear(); }

	/** The overlay's size as the uploader knows it. */
	uint32_t Width() const { return this->width; }
	uint32_t Height() const { return this->height; }

	/** Whether the next plan is a full upload. */
	bool WantsFullUpload() const { return this->full; }

	/** How many regions are waiting, before merging. */
	size_t PendingRegions() const { return this->dirty.size(); }

	/**
	 * Marks @p rect as changed. The rectangle is clipped to the overlay; one
	 * entirely outside it is ignored rather than refused, because a window
	 * dragged off the edge legitimately reports bounds that are partly gone.
	 */
	void MarkDirty(const OverlayRect &rect)
	{
		if (this->full) return;
		const OverlayRect clipped = this->Clip(rect);
		if (clipped.IsEmpty()) return;
		this->dirty.push_back(clipped);
	}

	/**
	 * Builds this frame's plan and clears what it consumed, so a frame that
	 * follows an unchanged one plans nothing.
	 */
	UploadPlan PlanFrame()
	{
		UploadPlan plan;
		if (this->width == 0 || this->height == 0) return plan;

		if (this->full) {
			plan.full = true;
			plan.regions.push_back(OverlayRect{0, 0, static_cast<int32_t>(this->width), static_cast<int32_t>(this->height)});
			this->full = false;
		} else {
			plan.regions = Merge(this->dirty);
			if (plan.regions.size() > MAX_UPLOAD_REGIONS) plan.regions = {BoundingBox(plan.regions)};
		}
		this->dirty.clear();

		for (const OverlayRect &region : plan.regions) {
			plan.bytes += static_cast<uint64_t>(OverlayRowBytes(region)) * region.height;
		}

		++this->frames;
		if (!plan.IsEmpty()) {
			++this->uploading_frames;
			this->uploads += plan.regions.size();
			this->bytes += plan.bytes;
			if (plan.full) ++this->full_uploads;
		}
		return plan;
	}

	/** Frames planned, frames that uploaded anything, uploads, full uploads, bytes. */
	uint64_t Frames() const { return this->frames; }
	uint64_t UploadingFrames() const { return this->uploading_frames; }
	uint64_t Uploads() const { return this->uploads; }
	uint64_t FullUploads() const { return this->full_uploads; }
	uint64_t Bytes() const { return this->bytes; }

	/** One line for a support dump. */
	std::string Describe() const
	{
		return fmt::format("{}x{} overlay, {} frames, {} of them uploading, {} uploads ({} full), {} bytes", this->width, this->height, this->frames, this->uploading_frames, this->uploads, this->full_uploads, this->bytes);
	}

	/** Whether @p regions are pairwise disjoint, which a plan's always are. */
	static bool AreDisjoint(const std::vector<OverlayRect> &regions)
	{
		for (size_t a = 0; a < regions.size(); ++a) {
			for (size_t b = a + 1; b < regions.size(); ++b) {
				if (Overlaps(regions[a], regions[b])) return false;
			}
		}
		return true;
	}

private:
	/** Whether @p a and @p b share a pixel. */
	static bool Overlaps(const OverlayRect &a, const OverlayRect &b)
	{
		return a.left < b.left + b.width && b.left < a.left + a.width && a.top < b.top + b.height && b.top < a.top + a.height;
	}

	/** How many pixels @p rect holds. */
	static uint64_t Area(const OverlayRect &rect)
	{
		return static_cast<uint64_t>(rect.width) * rect.height;
	}

	/**
	 * Whether @p a and @p b are merged.
	 *
	 * Two that share a pixel always are, whatever it costs: the alternative is
	 * uploading that pixel twice in one frame, which is the thing this class
	 * exists to prevent, and it is what keeps a plan's regions disjoint. Note
	 * that overlapping is not enough to make the merge free — two long
	 * rectangles crossing in an L overlap in a corner and have a bounding box
	 * far larger than either.
	 *
	 * Two that do not share a pixel are merged only when the box around them
	 * holds no more pixels than they do separately, which is true of rectangles
	 * sharing a flush edge and false of rectangles touching at a corner. Those
	 * stay apart rather than dragging the empty quadrants between them into the
	 * upload.
	 */
	static bool WorthMerging(const OverlayRect &a, const OverlayRect &b)
	{
		return Overlaps(a, b) || Area(Union(a, b)) <= Area(a) + Area(b);
	}

	/** The smallest rectangle holding both. */
	static OverlayRect Union(const OverlayRect &a, const OverlayRect &b)
	{
		const int32_t left = std::min(a.left, b.left);
		const int32_t top = std::min(a.top, b.top);
		const int32_t right = std::max(a.left + a.width, b.left + b.width);
		const int32_t bottom = std::max(a.top + a.height, b.top + b.height);
		return OverlayRect{left, top, right - left, bottom - top};
	}

	/** The smallest rectangle holding all of @p regions. */
	static OverlayRect BoundingBox(const std::vector<OverlayRect> &regions)
	{
		OverlayRect box = regions.front();
		for (const OverlayRect &region : regions) box = Union(box, region);
		return box;
	}

	/** Merges rectangles until no pair is worth merging. */
	static std::vector<OverlayRect> Merge(const std::vector<OverlayRect> &input)
	{
		std::vector<OverlayRect> merged;
		for (const OverlayRect &rect : input) {
			OverlayRect current = rect;
			bool absorbed = true;
			while (absorbed) {
				absorbed = false;
				for (size_t index = 0; index < merged.size();) {
					if (!WorthMerging(current, merged[index])) {
						++index;
						continue;
					}
					current = Union(current, merged[index]);
					merged.erase(merged.begin() + index);
					absorbed = true;
				}
			}
			merged.push_back(current);
		}
		return merged;
	}

	/** @p rect clipped to the overlay. */
	OverlayRect Clip(const OverlayRect &rect) const
	{
		if (rect.IsEmpty()) return OverlayRect{};
		const int32_t left = std::max<int32_t>(rect.left, 0);
		const int32_t top = std::max<int32_t>(rect.top, 0);
		const int32_t right = std::min<int32_t>(rect.left + rect.width, static_cast<int32_t>(this->width));
		const int32_t bottom = std::min<int32_t>(rect.top + rect.height, static_cast<int32_t>(this->height));
		if (right <= left || bottom <= top) return OverlayRect{};
		return OverlayRect{left, top, right - left, bottom - top};
	}

	uint32_t width = 0;
	uint32_t height = 0;
	bool full = false;
	std::vector<OverlayRect> dirty;
	uint64_t frames = 0;
	uint64_t uploading_frames = 0;
	uint64_t uploads = 0;
	uint64_t full_uploads = 0;
	uint64_t bytes = 0;
};

}

#endif /* WORLD3D_BACKEND_OVERLAY_UPLOADER_H */
