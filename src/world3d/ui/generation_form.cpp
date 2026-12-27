/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "generation_form.h"
#include <charconv>
namespace World3D::UI {
namespace {
GenerationIssue ReadForm(const GenerationForm &form, Frontend::GenerationRequest &request)
{
	if (form.seed_mode != Frontend::SeedMode::Automatic && form.seed_mode != Frontend::SeedMode::Exact) return GenerationIssue::SeedMode;
	if (form.landscape > 3) return GenerationIssue::Landscape;
	if(form.profile!=Frontend::GenerationProfile::LandscapePreview && form.profile!=Frontend::GenerationProfile::FullGame)return GenerationIssue::Profile;
	if(!std::has_single_bit(form.width) || !Frontend::ValidGenerationSize(std::countr_zero(form.width),form.profile))return GenerationIssue::Width;
	if(!std::has_single_bit(form.height) || !Frontend::ValidGenerationSize(std::countr_zero(form.height),form.profile))return GenerationIssue::Height;
	if(form.profile==Frontend::GenerationProfile::FullGame && form.include_road_example)return GenerationIssue::PreviewExample;
	request = {form.seed_mode,0,uint8_t(std::countr_zero(form.width)),uint8_t(std::countr_zero(form.height)),form.landscape,form.include_road_example,form.profile};
	if (form.seed_mode == Frontend::SeedMode::Automatic) return GenerationIssue::None;
	if (form.exact_seed.empty()) return GenerationIssue::SeedRequired;
	for (unsigned char c : form.exact_seed) if (c < '0' || c > '9') return GenerationIssue::SeedSyntax;
	const auto *begin = form.exact_seed.data(), *end = begin + form.exact_seed.size();
	const auto parsed = std::from_chars(begin, end, request.seed);
	if (parsed.ec == std::errc::result_out_of_range) return GenerationIssue::SeedOverflow;
	if (parsed.ec != std::errc{} || parsed.ptr != end) return GenerationIssue::SeedSyntax;
	if (request.seed == UINT32_MAX) return GenerationIssue::SeedReserved;
	return GenerationIssue::None;
}
}
GenerationIssue GenerationForm::Issue() const
{
	Frontend::GenerationRequest ignored; return ReadForm(*this, ignored);
}
Backend::Result<Frontend::GenerationRequest> GenerationForm::Validate() const
{
	Frontend::GenerationRequest request; const auto issue = ReadForm(*this, request);
	if (issue == GenerationIssue::None) return request;
	// Diagnostic text only; the native UI maps typed issues to localized StringIDs.
	static constexpr std::array<const char *, 11> messages{"", "invalid seed mode", "invalid original landscape choice",
		"width is invalid for the generation profile", "height is invalid for the generation profile", "exact seed is empty", "exact seed must contain ASCII decimal digits",
		"exact seed exceeds uint32 range", "UINT32_MAX is reserved for native automatic seed selection", "invalid generation profile", "example roads are only supported by the landscape preview"};
	return Backend::Error(Backend::ErrorCategory::InvalidData, messages[size_t(issue)]);
}
}
