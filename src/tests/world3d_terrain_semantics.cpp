/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/terrain_semantics.h"
#include "../world3d/landscape/terrain_build.h"
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
namespace {
constexpr uint64_t SemanticGeneration=0xfedcba9876543210ULL;
std::vector<Snapshot::TerrainRecord> SemanticTiles()
{
	std::vector<Snapshot::TerrainRecord> tiles; for (uint32_t y=0;y<2;++y) for (uint32_t x=0;x<2;++x) { Snapshot::TerrainRecord t; t.key={RenderObjectCategory::Tile,y*2+x,SemanticGeneration}; t.x=x; t.y=y; t.base_height=4; t.tile_class=Snapshot::TileClass::Clear; tiles.push_back(t); } return tiles;
}
}
TEST_CASE("W09-017 triangle ownership preserves shared colour geometry and every interior CPU pixel resolves actual full tile key")
{
	const auto tiles=SemanticTiles(); const auto source=BuildTerrain(tiles,{0,0},2,2); REQUIRE(source); CHECK(source->vertices.size()==9); REQUIRE(source->faces.size()==8);
	const auto normals=TerrainNormals(*source); REQUIRE(normals); CHECK(normals->faces==source->faces); const auto uv=TerrainUV(*normals); REQUIRE(uv); CHECK(uv->faces==source->faces); const auto descriptor=TerrainDescriptor(*uv); REQUIRE(descriptor); const auto colours=descriptor->colours; Scene::MaterialDescriptor material;
	const auto primitives=TerrainSemantics(*uv,*descriptor,material); REQUIRE(primitives); REQUIRE(primitives->size()==4); std::vector<Scene::SemanticKey> keys; for (const auto &p:*primitives) keys.push_back({p.instance.object_id,p.layer}); const auto table=Scene::SemanticIdTable::Build(keys); REQUIRE(table); CHECK(table->Keys().size()==4); std::vector<Scene::MeshDescriptor> ids; for (const auto &p:*primitives) { const auto mesh=Scene::BuildSemanticMesh(p,*table); REQUIRE(mesh); ids.push_back(*mesh); }
	for (uint32_t py=0;py<32;++py) for (uint32_t px=0;px<32;++px) {
		const double x=(px+.5)/16,z=(py+.5)/16; const RenderObjectKey expected{RenderObjectCategory::Tile,(py/16)*2+px/16,SemanticGeneration}; size_t hits=0;
		for (const auto &mesh:ids) for (size_t i=0;i<mesh.indices.size();i+=3) { const auto ia=mesh.indices[i],ib=mesh.indices[i+1],ic=mesh.indices[i+2]; const auto a=mesh.positions[ia],b=mesh.positions[ib],c=mesh.positions[ic]; const double area=(b.z-a.z)*(c.x-a.x)-(b.x-a.x)*(c.z-a.z); const double u=((z-a.z)*(c.x-a.x)-(x-a.x)*(c.z-a.z))/area,v=((b.z-a.z)*(x-a.x)-(b.x-a.x)*(z-a.z))/area; if (u<-1e-8 || v<-1e-8 || u+v>1+1e-8) continue; ++hits; std::array<uint8_t,3> rgb{}; for (size_t channel=0;channel<3;++channel) rgb[channel]=uint8_t(std::lround(255*((1-u-v)*mesh.colours[ia][channel]+u*mesh.colours[ib][channel]+v*mesh.colours[ic][channel]))); const auto key=table->Decode(rgb); REQUIRE(key); CHECK(key->object==expected); CHECK(key->layer==Scene::RenderLayer::Terrain); }
		CHECK(hits>=1);
	}
	CHECK(descriptor->colours==colours); CHECK(descriptor->positions.size()==9); CHECK(descriptor->indices==source->indices);
}
TEST_CASE("W09-017 foundation split walls skirts and proxy faces retain source owners and malformed pairings reject")
{
	auto tiles=SemanticTiles(); tiles.resize(2); tiles[0].slope=1; tiles[1].slope=8; Snapshot::InfrastructureRecord f; f.key=tiles[0].key; f.has_foundation=true; f.surface_base_height=4; f.surface_slope=33; const std::array infra{f}; const auto top=BuildTerrain(tiles,{0,0},2,1,infra),skirts=BuildTerrainSkirts(tiles,{0,0},2,1,infra); REQUIRE(top); REQUIRE(skirts); REQUIRE(top->faces.size()==top->indices.size()/3); REQUIRE(skirts->faces.size()==skirts->indices.size()/3); size_t walls=0; for (const auto &face:top->faces) { CHECK(face.owner==tiles[face.x].key); walls+=face.wall; } CHECK(walls>0); for (const auto &face:skirts->faces) { CHECK(face.wall); CHECK(face.owner==tiles[face.x].key); }
	const auto input=SemanticTiles(); const auto proxy=BuildTerrainProxy(input,{0,0},2,2); REQUIRE(proxy); CHECK(proxy->vertices.size()==9); CHECK(proxy->faces.size()==8); const auto descriptor=TerrainDescriptor(*proxy); REQUIRE(descriptor); Scene::MaterialDescriptor material; REQUIRE(TerrainSemantics(*proxy,*descriptor,material));
	auto wrong=*descriptor; wrong.positions[0].y+=.25f; CHECK_FALSE(TerrainSemantics(*proxy,wrong,material)); auto bad=*proxy; bad.faces[0].owner.generation=0; CHECK_FALSE(TerrainSemantics(bad,*descriptor,material)); bad=*proxy; bad.faces[0].owner.category=RenderObjectCategory::Object; CHECK_FALSE(TerrainSemantics(bad,*descriptor,material)); bad=*proxy; bad.faces.pop_back(); CHECK_FALSE(TerrainSemantics(bad,*descriptor,material)); bad=*proxy; bad.faces[0].x=100; CHECK_FALSE(TerrainSemantics(bad,*descriptor,material));
	auto missing=input; missing.pop_back(); CHECK_FALSE(BuildTerrainProxy(missing,{0,0},2,2)); const auto empty=TerrainSemantics({},Scene::MeshDescriptor{},material); REQUIRE(empty); CHECK(empty->empty());
}
TEST_CASE("W09-017 aliased owner at another tile rejects and complete worker mesh metadata produces semantics")
{
	const auto tiles=SemanticTiles(); auto geometry=BuildTerrainProxy(tiles,{0,0},2,2); REQUIRE(geometry); const auto descriptor=TerrainDescriptor(*geometry); REQUIRE(descriptor); Scene::MaterialDescriptor material;
	geometry->faces[2].owner=geometry->faces[0].owner; CHECK_FALSE(TerrainSemantics(*geometry,*descriptor,material));
	const auto top=BuildTerrain(tiles,{0,0},2,2),skirts=BuildTerrainSkirts(tiles,{0,0},2,2); REQUIRE(top); REQUIRE(skirts); auto all=*top; const auto offset=uint32_t(all.vertices.size()); all.vertices.insert(all.vertices.end(),skirts->vertices.begin(),skirts->vertices.end()); for (auto i:skirts->indices) all.indices.push_back(i+offset); all.faces.insert(all.faces.end(),skirts->faces.begin(),skirts->faces.end());
	const auto normals=TerrainNormals(all); REQUIRE(normals); const auto uv=TerrainUV(*normals); REQUIRE(uv); const auto displayed=TerrainDescriptor(*uv); REQUIRE(displayed); const auto semantics=TerrainSemantics(*uv,*displayed,material); REQUIRE(semantics); CHECK(semantics->size()==4);
}
