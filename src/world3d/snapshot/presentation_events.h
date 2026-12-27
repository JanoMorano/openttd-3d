/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file presentation_events.h Owned settings and minimal presentation invalidation. */

#ifndef WORLD3D_SNAPSHOT_PRESENTATION_EVENTS_H
#define WORLD3D_SNAPSHOT_PRESENTATION_EVENTS_H

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace World3D::Snapshot {

enum class PresentationInvalidation : uint8_t { Rematerialize, Remesh, RendererReconfigure };
enum class PresentationSetting : uint8_t { CompanyColours, Transparency, ClimatePalette, Quality };

struct CompanyColours {
	uint32_t id = 0;
	uint8_t colour = 0;
	std::vector<std::array<uint8_t, 3>> liveries; ///< Primary,secondary,enabled flags in source scheme order.
	bool operator==(const CompanyColours &) const = default;
};

struct PresentationState {
	std::vector<CompanyColours> companies;
	uint32_t transparency = 0;
	uint32_t invisibility = 0;
	uint8_t climate = 0; ///< Exact source climate palette selection,not animated GUI palette bytes.
	uint8_t quality = 1; ///< Exact existing quality preset ordinal: low0,default1,high2.
	uint8_t voxel_detail = 3; ///< Local geometry budget ordinal: 33%,50%,75%,100%; independent of renderer quality.
	uint32_t msaa = 0;
	uint32_t anisotropy = 8;
	bool signals_right = false;
	bool show_reservations = false;
	bool operator==(const PresentationState &) const = default;
};

struct PresentationEvent {
	PresentationSetting setting;
	PresentationInvalidation invalidation;
};

struct PresentationBatch {
	bool admitted = false;
	PresentationState state;
	std::vector<PresentationEvent> events;
};

/** Source-owned exact setting comparison; initial observation is a baseline. */
class PresentationEvents {
public:
	std::vector<PresentationEvent> Observe(PresentationState state);
private:
	std::optional<PresentationState> previous;
};

} // namespace World3D::Snapshot

#endif /* WORLD3D_SNAPSHOT_PRESENTATION_EVENTS_H */
