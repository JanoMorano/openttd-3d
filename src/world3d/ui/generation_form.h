/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_UI_GENERATION_FORM_H
#define WORLD3D_UI_GENERATION_FORM_H
#include "../frontend/contracts.h"
#include <string>
namespace World3D::UI {
enum class GenerationIssue { None, SeedMode, Landscape, Width, Height, SeedRequired, SeedSyntax, SeedOverflow, SeedReserved, Profile, PreviewExample };
/** UI-owned values only. Start dispatch/session state belongs to the frontend owner. */
struct GenerationForm {
	Frontend::SeedMode seed_mode = Frontend::SeedMode::Automatic;
	std::string exact_seed = "0";
	uint16_t width = 64, height = 64;
	uint8_t landscape = 0;
	bool include_road_example = false;
	Frontend::GenerationProfile profile = Frontend::GenerationProfile::LandscapePreview;
	GenerationIssue Issue() const;
	Backend::Result<Frontend::GenerationRequest> Validate() const;
};
}
#endif
