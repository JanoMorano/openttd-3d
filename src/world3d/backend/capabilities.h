/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file capabilities.h What the active renderer can do, normalised once (W04-017). */

#ifndef WORLD3D_BACKEND_CAPABILITIES_H
#define WORLD3D_BACKEND_CAPABILITIES_H

#include "config.h"
#include "result.h"

#include "../../core/format.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace World3D::Backend {

/**
 * What a backend reports about itself and its device. Every consumer —
 * diagnostics, the settings screen, a test — reads these same normalised
 * values, so "what does this machine support?" has one answer rather than one
 * per caller.
 *
 * Raw values from a driver are inconsistent in ways that matter: sample counts
 * arrive unsorted and with duplicates, format names differ in case, and limits
 * of zero mean "unknown" in some drivers and "unsupported" in others.
 * Normalise() resolves all of that once, at initialisation.
 */
struct RendererCapabilities {
	BackendApi api = BackendApi::Auto; ///< Which backend produced these values.
	std::string device; ///< The adapter's own name, as the driver reports it.
	std::string driver; ///< Driver or API version string.
	uint32_t max_texture_size = 0; ///< Largest square texture edge, in texels.
	uint32_t max_render_targets = 0; ///< Colour attachments per pass.
	uint32_t max_anisotropy = 1; ///< Largest anisotropy the sampler accepts.
	std::vector<uint32_t> msaa_sample_counts; ///< Sample counts the device offers, ascending and unique.
	std::vector<std::string> texture_formats; ///< Format names, lower-case and sorted.
	bool instancing = false; ///< Whether instanced draws are available.
	bool timestamp_queries = false; ///< Whether GPU timestamps can be read back.

	/**
	 * Puts the reported values into their canonical shape: sample counts
	 * ascending and unique with the mandatory 1 present, format names
	 * lower-cased, sorted and deduplicated, and anisotropy clamped into the
	 * range the configuration may ask for.
	 */
	void Normalise()
	{
		this->msaa_sample_counts.push_back(1);
		std::sort(this->msaa_sample_counts.begin(), this->msaa_sample_counts.end());
		this->msaa_sample_counts.erase(std::unique(this->msaa_sample_counts.begin(), this->msaa_sample_counts.end()), this->msaa_sample_counts.end());
		for (std::string &format : this->texture_formats) {
			for (char &character : format) character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
		}
		std::sort(this->texture_formats.begin(), this->texture_formats.end());
		this->texture_formats.erase(std::unique(this->texture_formats.begin(), this->texture_formats.end()), this->texture_formats.end());
		this->max_anisotropy = std::clamp(this->max_anisotropy, MINIMUM_ANISOTROPY, MAXIMUM_ANISOTROPY);
	}

	/** Whether @p samples is a count this device offers. */
	bool SupportsMsaa(uint32_t samples) const
	{
		const uint32_t wanted = samples == 0 ? 1 : samples;
		return std::find(this->msaa_sample_counts.begin(), this->msaa_sample_counts.end(), wanted) != this->msaa_sample_counts.end();
	}

	/** Whether @p format, in any case, is one this device offers. */
	bool SupportsFormat(std::string format) const
	{
		for (char &character : format) character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
		return std::find(this->texture_formats.begin(), this->texture_formats.end(), format) != this->texture_formats.end();
	}

	/** One line for a log or a support dump; the same text for every consumer. */
	std::string Describe() const
	{
		std::string samples;
		for (uint32_t count : this->msaa_sample_counts) {
			if (!samples.empty()) samples += '/';
			samples += fmt::format("{}", count);
		}
		return fmt::format("{} on {} ({}), texture {} targets {} anisotropy {} msaa {} formats {} instancing {} timestamps {}", BackendApiName(this->api), this->device.empty() ? "unknown device" : this->device, this->driver.empty() ? "unknown driver" : this->driver, this->max_texture_size, this->max_render_targets, this->max_anisotropy, samples, this->texture_formats.size(), this->instancing ? "yes" : "no", this->timestamp_queries ? "yes" : "no");
	}

	bool operator==(const RendererCapabilities &other) const = default;
};

/**
 * Holds the capabilities of the live device. They are published once, at
 * initialisation, and then frozen: a caller that has read "this device does
 * 8x MSAA" must not find that changed under it mid-frame.
 *
 * The one thing that legitimately changes them is a device recreation, which
 * is a new device and may genuinely differ. That path is explicit, and it
 * counts, so a regression that republishes on every frame is visible.
 */
class CapabilityRegistry {
public:
	/** Whether capabilities have been published. */
	bool IsPublished() const { return this->published; }

	/** How many times capabilities have been published. */
	uint32_t Publications() const { return this->publications; }

	/** The live values; empty until the first publication. */
	const RendererCapabilities &Get() const { return this->capabilities; }

	/**
	 * Publishes @p capabilities, normalising them first. Refused once they are
	 * frozen: after initialisation the only way to change them is a device
	 * recreation, which says so.
	 */
	Status Publish(RendererCapabilities capabilities)
	{
		if (this->published) {
			return Failure(ErrorCategory::Internal, "renderer capabilities are frozen after initialisation; a new device must be published through DeviceRecreated()");
		}
		capabilities.Normalise();
		this->capabilities = std::move(capabilities);
		this->published = true;
		++this->publications;
		return Status::Ok();
	}

	/** Publishes the capabilities of a device that replaced the previous one. */
	Status DeviceRecreated(RendererCapabilities capabilities)
	{
		if (!this->published) return Failure(ErrorCategory::Internal, "no device has published its capabilities yet");
		capabilities.Normalise();
		this->capabilities = std::move(capabilities);
		++this->publications;
		return Status::Ok();
	}

	/** Forgets everything, e.g. when the backend is shut down. */
	void Clear()
	{
		this->capabilities = {};
		this->published = false;
	}

private:
	RendererCapabilities capabilities;
	bool published = false;
	uint32_t publications = 0;
};

}

#endif /* WORLD3D_BACKEND_CAPABILITIES_H */
