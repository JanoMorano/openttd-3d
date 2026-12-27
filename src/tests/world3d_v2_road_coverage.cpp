/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../road_type.h"
#include "../road.h"
#include "../road_map.h"
#include "../world3d/snapshot/openttd_world_source.h"
#include <filesystem>
#include <fstream>

namespace {
nlohmann::json RoadCoverageFile(const char *name)
{
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/roads"/name);
	REQUIRE(file.good());
	return nlohmann::json::parse(file);
}
}

TEST_CASE("W41-001 base road and tram coverage has no missing native topology")
{
	// A missing base type, wrong edge orientation or omitted topology must fail.
	const auto j=RoadCoverageFile("coverage.json");
	REQUIRE(j.at("families").size()==2);
	CHECK(j.at("families")[0].at("native_type")==ROADTYPE_ROAD);
	CHECK(j.at("families")[1].at("native_type")==ROADTYPE_TRAM);
	CHECK(j.at("families")[0].at("label")=="ROAD");
	CHECK(j.at("families")[1].at("label")=="ELRL");
	CHECK(j.at("edges")==nlohmann::json::array({"NW:z-","SW:x+","SE:z+","NE:x-"}));
	const std::array<const char *,16> classes{"empty","end","end","corner","end","straight","corner","junction","end","corner","straight","junction","corner","junction","junction","cross"};
	for(const auto &family:j.at("families")) {
		REQUIRE(family.at("topology").size()==16);
		for(unsigned bits=0;bits<16;++bits) {
			CAPTURE(family.at("label"),bits);
			const auto &row=family.at("topology")[bits];
			CHECK(row.at("bits")==bits); CHECK(row.at("kind")==classes[bits]);
		}
	}
	CHECK(j.at("unknown_base_keys")==0);
	CHECK(j.at("external_types")=="volumetric-proxy-with-native-topology");
	const auto provenance=RoadCoverageFile("provenance.json");
	CHECK(provenance.at("license")=="GPL-2.0-only");
	CHECK(provenance.at("upstream").at("revision")=="e68bd9b7cb60305aa98c687b6836e0e0b08e2847");
	CHECK(provenance.at("newgrf")==nullptr);
	CHECK(provenance.at("native_authority")=="src/table/roadtypes.h");
}

TEST_CASE("W41-001 coverage keys match original native road and tram records")
{
	Map::Allocate(64,64); ResetRoadTypes();
	const auto j=RoadCoverageFile("coverage.json");
	for(unsigned bits=0;bits<16;++bits) {
		const auto tile=TileXY(2+bits,2);
		MakeRoadNormal(tile,static_cast<RoadBits>(bits),ROADTYPE_ROAD,ROADTYPE_TRAM,TownID::Invalid(),OWNER_NONE,OWNER_NONE);
		CHECK(j.at("families")[0].at("native_type")==GetRoadTypeRoad(tile));
		CHECK(j.at("families")[1].at("native_type")==GetRoadTypeTram(tile));
		CHECK(j.at("families")[0].at("topology")[bits].at("bits")==GetRoadBits(tile,RoadTramType::Road).base());
		CHECK(j.at("families")[1].at("topology")[bits].at("bits")==GetRoadBits(tile,RoadTramType::Tram).base());
	}
}

TEST_CASE("W41-002 snapshot owns distinct road and tram connections")
{
	Map::Allocate(64,64);ResetRoadTypes();
	const auto tile=TileXY(2,2);
	MakeRoadNormal(tile,ROAD_X,ROADTYPE_ROAD,ROADTYPE_TRAM,TownID::Invalid(),OWNER_NONE,OWNER_NONE);
	SetRoadBits(tile,ROAD_Y,RoadTramType::Tram);
	World3D::Snapshot::SourceCaptureContext context;context.revision=1;
	context.generations[{World3D::RenderObjectCategory::Tile,tile.base()}]=1;
	const auto chunk=World3D::Snapshot::OpenTTDWorldSource(context).ReadChunk({0,0});
	const auto found=std::ranges::find_if(chunk.infrastructure,[&](const auto &v){return v.key.authoritative_id==tile.base();});REQUIRE(found!=chunk.infrastructure.end());
	CHECK(found->road_bits==15);CHECK(found->road_connections==10);CHECK(found->tram_connections==5);
}
