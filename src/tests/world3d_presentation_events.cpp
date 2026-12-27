/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file world3d_presentation_events.cpp Exact minimal setting invalidation fixtures. */

#include "../world3d/snapshot/presentation_events.h"
#include "../world3d/snapshot/openttd_presentation_events.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../company_base.h"
#include "../transparency.h"
#include "../settings_type.h"
#include "../world3d/backend/config.h"
#include <thread>

using namespace World3D::Snapshot;

TEST_CASE("W07-009 each setting requests exactly its minimal class")
{
	PresentationEvents events;
	PresentationState state;
	CHECK(events.Observe(state).empty());
	state.companies.push_back({0, 3, {{1, 2, 0}}});
	state.transparency = 2; state.invisibility = 4; state.climate = 1;
	state.quality = 2; state.msaa = 4; state.anisotropy = 16;
	const auto changed = events.Observe(state);
	REQUIRE(changed.size() == 4);
	const PresentationSetting settings[] = {PresentationSetting::CompanyColours, PresentationSetting::Transparency,
		PresentationSetting::ClimatePalette, PresentationSetting::Quality};
	for (size_t i = 0; i < 4; ++i) {
		CHECK(changed[i].setting == settings[i]);
		CHECK(changed[i].invalidation == (i == 3 ? PresentationInvalidation::RendererReconfigure : PresentationInvalidation::Rematerialize));
		CHECK(changed[i].invalidation != PresentationInvalidation::Remesh);
	}
	CHECK(events.Observe(state).empty());
	state.companies[0].liveries[0][1] = 7;
	const auto livery = events.Observe(state);
	REQUIRE(livery.size() == 1);
	CHECK(livery[0].setting == PresentationSetting::CompanyColours);
	CHECK(livery[0].invalidation == PresentationInvalidation::Rematerialize);
	state.invisibility = 8;
	const auto invisible = events.Observe(state);
	REQUIRE(invisible.size() == 1);
	CHECK(invisible[0].setting == PresentationSetting::Transparency);
	state.msaa = 8;
	const auto quality = events.Observe(state);
	REQUIRE(quality.size() == 1);
	CHECK(quality[0].invalidation == PresentationInvalidation::RendererReconfigure);
	CHECK(changed[0].setting == PresentationSetting::CompanyColours);
}

struct PresentationCleanup {
	TransparencyOptions transparency = _transparency_opt, invisible = _invisibility_opt;
	LandscapeType climate = _settings_game.game_creation.landscape;
	~PresentationCleanup() {
		_company_pool.CleanPool(); _transparency_opt = this->transparency;
		_invisibility_opt = this->invisible; _settings_game.game_creation.landscape = this->climate;
	}
};

TEST_CASE("W07-009 captures actual native settings and owned company liveries")
{
	PresentationCleanup cleanup;
	REQUIRE(Company::CanAllocateItem());
	auto *company = Company::Create();
	company->colour = Colours::Begin;
	_transparency_opt.Reset(); _invisibility_opt.Reset();
	_settings_game.game_creation.landscape = LandscapeType::Temperate;
	World3D::Backend::RendererConfig config;
	OpenTTDPresentationEvents source;
	const auto baseline = source.Capture(config);
	REQUIRE(baseline.admitted); CHECK(baseline.events.empty());
	REQUIRE(baseline.state.companies.size() == 1);
	CHECK(baseline.state.companies[0].id == company->index.base());
	CHECK(baseline.state.companies[0].colour == 0);
	CHECK(baseline.state.companies[0].liveries.size() == to_underlying(LiveryScheme::End));
	company->colour = static_cast<Colours>(3);
	company->livery[LiveryScheme::Default].colour2 = static_cast<Colours>(5);
	_transparency_opt.Set(TransparencyOption::Trees); _invisibility_opt.Set(TransparencyOption::Houses);
	_settings_game.game_creation.landscape = LandscapeType::Arctic;
	config.quality = World3D::Backend::QualityPreset::High; config.msaa_samples = 8; config.anisotropy = 16;
	const auto changed = source.Capture(config);
	REQUIRE(changed.events.size() == 4);
	CHECK(changed.state.companies[0].colour == 3);
	CHECK(changed.state.companies[0].liveries[0][1] == 5);
	CHECK(changed.state.transparency == 2); CHECK(changed.state.invisibility == 4);
	CHECK(changed.state.climate == 1); CHECK(changed.state.quality == 2);
	CHECK(changed.state.msaa == 8); CHECK(changed.state.anisotropy == 16);
	CHECK(baseline.state.companies[0].colour == 0);
	CHECK(baseline.state.transparency == 0);
	CHECK(source.Capture(config).events.empty());
	_company_pool.CleanPool();
	const auto removed = source.Capture(config);
	REQUIRE(removed.events.size() == 1);
	CHECK(removed.events[0].setting == PresentationSetting::CompanyColours);
	CHECK(removed.state.companies.empty());
}

TEST_CASE("W07-009 rejects worker capture before native settings access")
{
	OpenTTDPresentationEvents source;
	World3D::Backend::RendererConfig config;
	PresentationBatch result;
	std::thread worker([&] { result = source.Capture(config); });
	worker.join();
	CHECK_FALSE(result.admitted); CHECK(result.events.empty()); CHECK(result.state.companies.empty());
}
