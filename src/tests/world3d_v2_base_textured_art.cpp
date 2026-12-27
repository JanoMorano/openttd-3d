/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../core/format.hpp"
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include "../safeguards.h"
namespace {
nlohmann::json BaseArtDocument(const char *name)
{
	const std::filesystem::path directory{WORLD3D_BASE_TEXTURED_ART_DIR};
	std::ifstream file(directory/name);REQUIRE(file);
	return nlohmann::json::parse(std::string{std::istreambuf_iterator<char>(file),{}});
}
bool Sha256Digest(const std::string &value)
{
	return value.size()==64 && value.find_first_not_of("0123456789abcdef")==std::string::npos;
}
}

// W44-009 RED: hidden so the standing full suites stay a clean regression signal.
// Run explicitly with [.world3d-base-textured-art]; it fails until 0 base keys are missing.
TEST_CASE("W44-009 base texture coverage names every required family against pinned OpenGFX sources","[.world3d-base-textured-art]") {
	const auto coverage=BaseArtDocument("base-coverage.json"),sources=BaseArtDocument("surface-map.json");
	REQUIRE(coverage.at("schema_version")==1);
	REQUIRE(coverage.at("kind")=="world3d-v2-base-texture-coverage");
	// The acceptance lists these base families; none may be dropped to make coverage look complete.
	const std::vector<std::string> required{"terrain","water","trees","roads","rails","signals","bridges","portals","facilities","houses","industries","objects"};
	const auto &families=coverage.at("families");REQUIRE(families.size()==required.size());
	std::set<std::string> pinned;
	for(const auto &patch:sources.at("patches")) {
		const auto id=patch.at("id").get<std::string>();
		// A name alone never admits a source; actual pixels need a path and a digest.
		REQUIRE(patch.contains("source_png"));
		CHECK_FALSE(patch.at("source_png").at("path").get<std::string>().empty());
		CHECK(Sha256Digest(patch.at("source_png").at("sha256").get<std::string>()));
		CHECK(pinned.insert(id).second);
	}
	std::set<std::string> covered;size_t missing=0,total=0;
	for(size_t index=0;index<required.size();++index) {
		const auto &entry=families.at(index);
		CHECK(entry.at("family")==required[index]);
		const auto &patches=entry.at("patches");CHECK_FALSE(patches.empty());
		for(const auto &patch:patches) {
			const auto id=patch.at("id").get<std::string>();
			CHECK(pinned.contains(id)); // Every required key resolves to an actual pinned source.
			CHECK(covered.insert(id).second); // One owning family per key.
			++total;if(!patch.at("bound").get<bool>())++missing;
		}
	}
	CHECK(covered==pinned); // No pinned source is left outside the required families.
	fmt::print("W44-009 base_texture_keys={} bound={} missing={}\n",total,total-missing,missing);std::fflush(stdout);
	// Acceptance is 0 missing base keys: actual OpenGFX textures bound to the base geometry,
	// not only a pinned source. Today only the four grass climates are sampled by geometry.
	CHECK(missing==0);
}
