/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file composite_metrics.h What the GUI composite costs, per frame (W05-018). */

#ifndef WORLD3D_BACKEND_COMPOSITE_METRICS_H
#define WORLD3D_BACKEND_COMPOSITE_METRICS_H

#include "overlay_uploader.h"
#include "result.h"

#include "../../core/format.hpp"

#include <array>
#include <cstdint>
#include <string>

namespace World3D::Backend {

/** How many frames the live ring keeps. */
inline constexpr size_t COMPOSITE_SAMPLE_RING = 240;

/** What one frame's GUI composition cost. */
struct CompositeSample {
	uint32_t regions = 0; ///< Dirty rectangles uploaded, after merging.
	uint64_t bytes = 0; ///< Payload uploaded.
	uint64_t upload_ns = 0; ///< CPU spent preparing and issuing the upload.
	uint64_t composite_ns = 0; ///< GPU spent compositing the overlay.

	/** Whether the frame did any GUI work at all. */
	constexpr bool IsQuiet() const { return this->regions == 0 && this->bytes == 0; }
};

/**
 * The last 240 frames of GUI composition.
 *
 * Four seconds at 60 Hz: long enough to hold a whole window drag or a full
 * cycle of palette animation, short enough that what it reports is what is
 * happening now rather than an average over a session.
 *
 * The totals are kept separately from the ring, so a session's cost is not lost
 * when the ring wraps. A ring that also had to be the total would either grow
 * without bound or forget.
 */
class CompositeMetrics {
public:
	/** Records one frame. */
	void Record(const CompositeSample &sample)
	{
		this->ring[this->next] = sample;
		this->next = (this->next + 1) % COMPOSITE_SAMPLE_RING;
		if (this->held < COMPOSITE_SAMPLE_RING) ++this->held;

		++this->frames;
		this->total_regions += sample.regions;
		this->total_bytes += sample.bytes;
		this->total_upload_ns += sample.upload_ns;
		this->total_composite_ns += sample.composite_ns;
		if (!sample.IsQuiet()) ++this->busy_frames;
	}

	/** Records what @p plan cost, so the caller does not restate it. */
	void RecordPlan(const UploadPlan &plan, uint64_t upload_ns, uint64_t composite_ns)
	{
		this->Record(CompositeSample{static_cast<uint32_t>(plan.regions.size()), plan.bytes, upload_ns, composite_ns});
	}

	/** How many samples the ring holds, and how many frames there have been. */
	size_t Held() const { return this->held; }
	uint64_t Frames() const { return this->frames; }
	uint64_t BusyFrames() const { return this->busy_frames; }

	/** The @p index-th sample, 0 being the oldest the ring still holds. */
	const CompositeSample &Sample(size_t index) const
	{
		const size_t oldest = this->held < COMPOSITE_SAMPLE_RING ? 0 : this->next;
		return this->ring[(oldest + index) % COMPOSITE_SAMPLE_RING];
	}

	/** The newest sample; a default one when nothing has been recorded. */
	const CompositeSample &Newest() const
	{
		static constexpr CompositeSample NOTHING{};
		if (this->held == 0) return NOTHING;
		return this->ring[(this->next + COMPOSITE_SAMPLE_RING - 1) % COMPOSITE_SAMPLE_RING];
	}

	/** Totals over every frame, not only the ring. */
	uint64_t TotalRegions() const { return this->total_regions; }
	uint64_t TotalBytes() const { return this->total_bytes; }
	uint64_t TotalUploadNanoseconds() const { return this->total_upload_ns; }
	uint64_t TotalCompositeNanoseconds() const { return this->total_composite_ns; }

	/** Bytes uploaded over the frames the ring holds. */
	uint64_t RingBytes() const
	{
		uint64_t bytes = 0;
		for (size_t index = 0; index < this->held; ++index) bytes += this->Sample(index).bytes;
		return bytes;
	}

	/** The busiest frame the ring holds, by payload. */
	uint64_t RingPeakBytes() const
	{
		uint64_t peak = 0;
		for (size_t index = 0; index < this->held; ++index) peak = std::max(peak, this->Sample(index).bytes);
		return peak;
	}

	/** Whether every frame the ring holds did nothing at all. */
	bool RingIsQuiet() const
	{
		for (size_t index = 0; index < this->held; ++index) {
			if (!this->Sample(index).IsQuiet()) return false;
		}
		return true;
	}

	/** Forgets everything, e.g. on entering the mode. */
	void Reset()
	{
		this->ring.fill(CompositeSample{});
		this->next = 0;
		this->held = 0;
		this->frames = 0;
		this->busy_frames = 0;
		this->total_regions = 0;
		this->total_bytes = 0;
		this->total_upload_ns = 0;
		this->total_composite_ns = 0;
	}

	/** One line for a support dump. */
	std::string Describe() const
	{
		return fmt::format("{} frames ({} busy), {} regions, {} bytes, {} us uploading, {} us compositing; last {} frames: {} bytes, peak {}",
			this->frames, this->busy_frames, this->total_regions, this->total_bytes,
			this->total_upload_ns / 1000, this->total_composite_ns / 1000,
			this->held, this->RingBytes(), this->RingPeakBytes());
	}

private:
	std::array<CompositeSample, COMPOSITE_SAMPLE_RING> ring{};
	size_t next = 0;
	size_t held = 0;
	uint64_t frames = 0;
	uint64_t busy_frames = 0;
	uint64_t total_regions = 0;
	uint64_t total_bytes = 0;
	uint64_t total_upload_ns = 0;
	uint64_t total_composite_ns = 0;
};

}

#endif /* WORLD3D_BACKEND_COMPOSITE_METRICS_H */
