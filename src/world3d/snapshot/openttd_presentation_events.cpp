/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file openttd_presentation_events.cpp Owned native setting capture,not renderer access. */

#include "../../stdafx.h"
#include "openttd_presentation_events.h"
#include "../../company_base.h"
#include "../../transparency.h"
#include "../../settings_type.h"
#include "../backend/config.h"

#include "../../safeguards.h"

namespace World3D::Snapshot {
PresentationBatch OpenTTDPresentationEvents::Capture(const Backend::RendererConfig &config)
{
	if (this->source_thread != std::this_thread::get_id()) return {};
	PresentationState state;
	for (const Company *company : Company::Iterate()) {
		CompanyColours colours{company->index.base(), to_underlying(company->colour), {}};
		for (LiveryScheme scheme : EnumRange(LiveryScheme::End)) {
			const auto &livery = company->livery[scheme];
			colours.liveries.push_back({to_underlying(livery.colour1), to_underlying(livery.colour2), livery.in_use.base()});
		}
		state.companies.push_back(std::move(colours));
	}
	state.transparency = _transparency_opt.base();
	state.invisibility = _invisibility_opt.base();
	state.climate = to_underlying(_settings_game.game_creation.landscape);
	static_assert(to_underlying(Backend::QualityPreset::Low) == 0 && to_underlying(Backend::QualityPreset::Default) == 1 && to_underlying(Backend::QualityPreset::High) == 2);
	state.quality = to_underlying(config.quality);
	state.voxel_detail = _settings_client.gui.world3d_geometry_detail;
	state.msaa = config.msaa_samples;
	state.anisotropy = config.anisotropy;
	state.signals_right = _settings_game.construction.train_signal_side == TrainSignalSide::Right ||
		(_settings_game.construction.train_signal_side == TrainSignalSide::RoadVehicleDrivingSide && _settings_game.vehicle.road_side == RoadVehicleDrivingSide::Right);
	state.show_reservations = _settings_client.gui.show_track_reservation;
	auto changes = this->events.Observe(state);
	return {true, std::move(state), std::move(changes)};
}
} // namespace World3D::Snapshot
