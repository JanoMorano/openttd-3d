/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/landscape_highlight.h"
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Picking;
TEST_CASE("W10-021 shared terrain vertices split only selected semantic faces without duplicate geometry") {
	Landscape::TerrainMesh geometry;
	for(const auto p:std::array{Vec3{0,0,0},Vec3{0,0,1},Vec3{1,0,1},Vec3{1,0,0}}) {Landscape::TerrainVertex v;v.position=p;v.tint={70,140,50,200};geometry.vertices.push_back(v);}
	const RenderObjectKey a{RenderObjectCategory::Tile,12,5},b{RenderObjectCategory::Tile,13,5};geometry.indices={0,1,2,0,2,3};geometry.faces={{a,0,0,false},{b,1,0,false}};
	const auto descriptor=Landscape::TerrainDescriptor(geometry);REQUIRE(descriptor);const auto base=std::make_shared<const Scene::MeshDescriptor>(*descriptor);
	const auto effect=BuildHoverHighlight(PickResult{a,PickLayer::Terrain,1,{0,0,0},{0,1,0},{0,0}});REQUIRE(effect);
	for(const auto material:std::array{Scene::MaterialDescriptor{},[] {Scene::MaterialDescriptor m;m.mode=Scene::MaterialMode::Transparent;m.base_colour={.05f,.3f,.6f,.72f};return m;}()}) {
		const auto output=HighlightLandscapeMesh(geometry,base,effect,material);REQUIRE(output);REQUIRE(*output);REQUIRE((*output)->indices.size()==6);CHECK(Scene::ValidateMeshDescriptor(**output));
		CHECK((*output)->bounds.min.x==base->bounds.min.x);CHECK((*output)->bounds.max.z==base->bounds.max.z);
		for(size_t corner=0;corner<6;++corner) {
			const auto old=base->indices[corner],next=(*output)->indices[corner];const auto &out=**output;
			CHECK(out.positions[next].x==base->positions[old].x);CHECK(out.positions[next].y==base->positions[old].y);CHECK(out.positions[next].z==base->positions[old].z);
			CHECK(out.normals[next].y==base->normals[old].y);CHECK(out.uv0[next]==base->uv0[old]);CHECK(out.company_mask[next]==base->company_mask[old]);CHECK(out.colours[next][3]==base->colours[old][3]);
			for(size_t c=0;c<3;++c)if(corner<3)CHECK(out.colours[next][c]*material.base_colour[c]==Approx(base->colours[old][c]*material.base_colour[c]*.65f+effect->tint[c]*.35f).margin(1e-6));else CHECK(out.colours[next][c]==base->colours[old][c]);
		}
		CHECK((*output)->indices[0]!=(*output)->indices[3]);CHECK((*output)->indices[2]!=(*output)->indices[4]);
		CHECK(base->indices==geometry.indices);CHECK(base->positions.size()==4);CHECK(base->colours[0]==descriptor->colours[0]);
		const auto off=HighlightLandscapeMesh(geometry,base,{},material);REQUIRE(off);CHECK(*off==base);
		auto stale=*effect;stale.target.generation++;const auto miss=HighlightLandscapeMesh(geometry,base,stale,material);REQUIRE(miss);CHECK(*miss==base);
	}
}
