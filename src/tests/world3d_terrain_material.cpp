/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/terrain_material.h"
#include <set>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
TEST_CASE("W09-012 copied clear and tree material states map literal climate coverage field and snow meanings")
{
	std::set<uint32_t> codes;
	for (uint8_t climate=0;climate<4;++climate) for (uint8_t ground=0;ground<5;++ground) for (uint8_t density=0;density<4;++density) for (bool snow:{false,true}) {
		Snapshot::TerrainRecord tile; tile.tile_class=Snapshot::TileClass::Clear; tile.ground=Snapshot::GroundClass(ground); tile.density=density; tile.snow=snow;
		for (uint8_t stage=1;stage<=(ground==3?9:1);++stage) { tile.field_type=ground==3?stage:0; const auto key=ClassifyTerrainMaterial(tile,climate); CHECK(key.ground==std::array{TerrainGround::Grass,TerrainGround::Rough,TerrainGround::Rocks,TerrainGround::Fields,TerrainGround::Desert}[ground]); CHECK(key.climate==climate); CHECK(key.density==density); CHECK(key.field_type==tile.field_type); CHECK(key.snow==snow); CHECK_FALSE(key.wall); CHECK(codes.insert(key.Code()).second); CHECK(Scene::ValidateMaterialDescriptor(TerrainMaterial(key))); CHECK(TerrainMaterial(key).mode==Scene::MaterialMode::Opaque); }
	}
	CHECK(codes.size()==416);
	for (uint8_t climate=0;climate<4;++climate) for (uint8_t ground=0;ground<5;++ground) for (uint8_t density=0;density<4;++density) {
		Snapshot::TerrainRecord tile; tile.tile_class=Snapshot::TileClass::Trees; tile.tree_ground=Snapshot::TreeGroundClass(ground); tile.tree_density=density; const auto key=ClassifyTerrainMaterial(tile,climate); const std::array base{TerrainGround::Grass,TerrainGround::Rough,climate==2?TerrainGround::Desert:TerrainGround::Grass,TerrainGround::Shore,climate==2?TerrainGround::Desert:TerrainGround::Rough}; CHECK(key.ground==base[ground]); CHECK(key.snow==((ground==2 || ground==4) && climate!=2)); CHECK(key.density==density); CHECK(key.climate==climate); CHECK(key.field_type==0);
	}
	Snapshot::TerrainRecord tile; tile.tile_class=Snapshot::TileClass::Clear; tile.ground=Snapshot::GroundClass::Grass; tile.density=3; const auto grass=ClassifyTerrainMaterial(tile,0); tile.snow=true; const auto snow=ClassifyTerrainMaterial(tile,0),wall=ClassifyTerrainMaterial(tile,0,true); CHECK(grass.Code()!=snow.Code()); CHECK(wall.Code()!=snow.Code()); CHECK(TerrainMaterial(grass).base_colour!=TerrainMaterial(snow).base_colour); CHECK(TerrainMaterial(wall).base_colour!=TerrainMaterial(snow).base_colour); tile.base_height=255; CHECK(ClassifyTerrainMaterial(tile,0)==snow); // No invented altitude-to-snow threshold.
}
TEST_CASE("W09-012 unknown material inputs remain normalized conspicuous diagnostics not invented source ground")
{
	Snapshot::TerrainRecord tile; tile.tile_class=Snapshot::TileClass::Clear; tile.density=3;
	for (int code=0;code<256;++code) { tile.ground=Snapshot::GroundClass(code); const auto key=ClassifyTerrainMaterial(tile,0); CHECK((key.ground==TerrainGround::Diagnostic)==(code>=5 || code==3)); if (key.ground==TerrainGround::Diagnostic) { const auto material=TerrainMaterial(key); CHECK(material.mode==Scene::MaterialMode::Emissive); CHECK(Scene::ValidateMaterialDescriptor(material)); CHECK(material.base_colour[0]>material.base_colour[1]); CHECK(material.base_colour[2]>material.base_colour[1]); } }
	tile.ground=Snapshot::GroundClass::Grass; CHECK(ClassifyTerrainMaterial(tile,255).ground==TerrainGround::Diagnostic); tile.density=4; CHECK(ClassifyTerrainMaterial(tile,0).ground==TerrainGround::Diagnostic); tile.density=3; tile.ground=Snapshot::GroundClass::Fields; tile.field_type=10; CHECK(ClassifyTerrainMaterial(tile,0).ground==TerrainGround::Diagnostic);
	tile.tile_class=Snapshot::TileClass::Unknown; CHECK(ClassifyTerrainMaterial(tile,0).ground==TerrainGround::Diagnostic); tile.tile_class=Snapshot::TileClass::Road; CHECK(ClassifyTerrainMaterial(tile,0).ground==TerrainGround::Grass);
	tile.tile_class=Snapshot::TileClass::Trees; tile.tree_density=3; for (int code=0;code<256;++code) { tile.tree_ground=Snapshot::TreeGroundClass(code); CHECK((ClassifyTerrainMaterial(tile,0).ground==TerrainGround::Diagnostic)==(code>=5)); }
}
