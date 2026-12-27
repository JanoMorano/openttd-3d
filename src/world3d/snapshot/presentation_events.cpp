/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file presentation_events.cpp Exact minimal setting-change classification. */

#include "presentation_events.h"
#include <tuple>

namespace World3D::Snapshot {
std::vector<PresentationEvent> PresentationEvents::Observe(PresentationState state)
{
	std::vector<PresentationEvent> result;
	if (this->previous) {
		const auto &old = *this->previous;
		if (old.companies != state.companies) result.push_back({PresentationSetting::CompanyColours, PresentationInvalidation::Rematerialize});
		if (std::tie(old.transparency, old.invisibility) != std::tie(state.transparency, state.invisibility)) {
			result.push_back({PresentationSetting::Transparency, PresentationInvalidation::Rematerialize});
		}
		if (old.climate != state.climate) result.push_back({PresentationSetting::ClimatePalette, PresentationInvalidation::Rematerialize});
		if (old.voxel_detail != state.voxel_detail) result.push_back({PresentationSetting::Quality, PresentationInvalidation::Remesh});
		if (std::tie(old.quality, old.msaa, old.anisotropy) != std::tie(state.quality, state.msaa, state.anisotropy)) {
			result.push_back({PresentationSetting::Quality, PresentationInvalidation::RendererReconfigure});
		}
	}
	this->previous = std::move(state);
	return result;
}
} // namespace World3D::Snapshot
