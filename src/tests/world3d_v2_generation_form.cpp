/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/ui/generation_form.h"
#include "../world3d/frontend/session.h"
#include "../world3d/backend/null_backend.h"
#include "../landscape_type.h"
#include "../genworld.h"
using namespace World3D;
using namespace World3D::UI;
using namespace World3D::Frontend;
namespace {
class CapturePort final : public SimulationPort {
public:
	std::vector<GenerationRequest> requested;
	Backend::Status RequestLandscape(GenerationTicket, const GenerationRequest &request) override { this->requested.push_back(request); return Backend::Status::Ok(); }
	Backend::Status CancelGeneration(GenerationTicket) override { return Backend::Status::Ok(); }
	GenerationProgress ReadProgress() const override { return {}; }
	std::optional<GeneratedWorld> TakeCompletedWorld() override { return {}; } // Never supplies a fake map/progress.
};
void Rejected(const GenerationForm &form, GenerationIssue issue)
{
	CHECK(form.Issue() == issue); const auto result = form.Validate(); REQUIRE_FALSE(result);
	CHECK(result.GetError().Category() == Backend::ErrorCategory::InvalidData);
}
}
TEST_CASE("W36-006 exact seeds include zero and last real seed but not native random sentinel")
{
	CHECK(GENERATE_NEW_SEED == uint32_t(4294967295U));
	GenerationForm form; form.seed_mode = SeedMode::Exact;
	for (const auto &[text, want] : std::vector<std::pair<std::string, uint32_t>>{{"0", 0}, {"202512", 202512}, {"4294967294", 4294967294U}, {"0000000000", 0}, {"000202512", 202512}}) {
		form.exact_seed = text; CHECK(form.Issue() == GenerationIssue::None); const auto result = form.Validate(); REQUIRE(result);
		CHECK(result.Value().seed_mode == SeedMode::Exact); CHECK(result.Value().seed == want); CHECK(form.exact_seed == text);
	}
}
TEST_CASE("W36-006 malformed exact seeds carry typed failures without rewriting text")
{
	GenerationForm form; form.seed_mode = SeedMode::Exact;
	for (const auto &[text, issue] : std::vector<std::pair<std::string, GenerationIssue>>{{"", GenerationIssue::SeedRequired},
		{"4294967295", GenerationIssue::SeedReserved}, {"4294967296", GenerationIssue::SeedOverflow}, {"999999999999999999999999999999", GenerationIssue::SeedOverflow},
		{"-1", GenerationIssue::SeedSyntax}, {"+1", GenerationIssue::SeedSyntax}, {" 1", GenerationIssue::SeedSyntax}, {"1 ", GenerationIssue::SeedSyntax},
		{"1x", GenerationIssue::SeedSyntax}, {"1.0", GenerationIssue::SeedSyntax}, {"0x10", GenerationIssue::SeedSyntax}, {"１２", GenerationIssue::SeedSyntax},
		{std::string("1\0x", 3), GenerationIssue::SeedSyntax}}) {
		form.exact_seed = text; Rejected(form, issue); CHECK(form.exact_seed == text);
	}
}
TEST_CASE("W36-006 Automatic retains inactive text without inventing an authoritative seed")
{
	GenerationForm form;
	for (const auto &text : {"0", "", "invalid", "4294967295", "999999999999999999999"}) {
		form.exact_seed = text; const auto request = form.Validate(); REQUIRE(request); CHECK(form.Issue() == GenerationIssue::None);
		CHECK(request.Value().seed_mode == SeedMode::Automatic); CHECK(request.Value().seed == 0); CHECK(form.exact_seed == text);
	}
}
TEST_CASE("W36-006 original climate values and rectangular 64 or 128 choices remain literal")
{
	CHECK(uint8_t(LandscapeType::Temperate) == 0); CHECK(uint8_t(LandscapeType::Arctic) == 1);
	CHECK(uint8_t(LandscapeType::Tropic) == 2); CHECK(uint8_t(LandscapeType::Toyland) == 3); CHECK(NUM_LANDSCAPE == 4);
	for (const auto &[width, log_x] : std::vector<std::pair<uint16_t, uint8_t>>{{64, 6}, {128, 7}})
		for (const auto &[height, log_y] : std::vector<std::pair<uint16_t, uint8_t>>{{64, 6}, {128, 7}})
			for (uint8_t climate : {0, 1, 2, 3}) {
				GenerationForm form; form.width = width; form.height = height; form.landscape = climate; form.include_road_example = true;
				const auto request = form.Validate(); REQUIRE(request); CHECK(request.Value().map_log2_x == log_x); CHECK(request.Value().map_log2_y == log_y);
				CHECK(request.Value().landscape == climate); CHECK(request.Value().include_road_example);
			}
}
TEST_CASE("W36-006 invalid climate dimension or mode cannot be silently clamped")
{
	for (uint16_t size : {0, 32, 63, 65, 127, 129, 256, 65535}) {
		GenerationForm form; form.width = size; Rejected(form, GenerationIssue::Width); CHECK(form.width == size);
		form.width = 64; form.height = size; Rejected(form, GenerationIssue::Height); CHECK(form.height == size);
	}
	for (uint8_t climate : {4, 5, 255}) { GenerationForm form; form.landscape = climate; Rejected(form, GenerationIssue::Landscape); CHECK(form.landscape == climate); }
	GenerationForm form; form.seed_mode = static_cast<SeedMode>(99); Rejected(form, GenerationIssue::SeedMode);
}
TEST_CASE("W36-006 validated Start is copied once through real session without a second form phase")
{
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({640, 400, 640, 400})); CapturePort port; FrontendSession session(port, backend); REQUIRE(session.Start());
	GenerationForm form; form.seed_mode = SeedMode::Exact; form.exact_seed = "202512"; form.landscape = 2; form.height = 128;
	const auto submitted = form.Validate(); REQUIRE(submitted); REQUIRE(session.BeginLandscape(submitted.Value()));
	form.exact_seed = "0"; form.landscape = 3; form.width = 128; form.height = 64; form.include_road_example = true;
	const auto next = form.Validate(); REQUIRE(next); CHECK_FALSE(session.BeginLandscape(next.Value())); REQUIRE(port.requested.size() == 1);
	CHECK(port.requested[0].seed == 202512); CHECK(port.requested[0].landscape == 2); CHECK(port.requested[0].map_log2_x == 6); CHECK(port.requested[0].map_log2_y == 7);
	CHECK_FALSE(port.requested[0].include_road_example); CHECK_FALSE(session.World()); CHECK(session.CurrentPhase() == Phase::Generating);
	REQUIRE(session.CancelGeneration()); const auto restored = form.Validate(); REQUIRE(restored);
	CHECK(form.exact_seed == "0"); CHECK(form.landscape == 3); CHECK(form.width == 128); CHECK(form.height == 64);
	CHECK(restored.Value().seed == 0); CHECK(restored.Value().include_road_example); CHECK(port.requested.size() == 1);
	const GenerationForm defaults; const auto request = defaults.Validate(); REQUIRE(request); CHECK(defaults.exact_seed == "0");
	CHECK(request.Value().seed_mode == SeedMode::Automatic); CHECK(request.Value().seed == 0); CHECK(request.Value().map_log2_x == 6); CHECK(request.Value().map_log2_y == 6);
	CHECK(request.Value().landscape == 0); CHECK_FALSE(request.Value().include_road_example);
}
