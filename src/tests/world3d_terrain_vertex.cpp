/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/terrain_vertex.h"
#include "../world3d/backend/null_backend.h"
#include <random>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
TEST_CASE("W09-006 packed terrain normal has literal axis codes bounded error and rejects malformed data")
{
	const std::array<Vec3,6> axes{{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}}}; const std::array<uint32_t,6> codes{511u,513u,511u<<10,513u<<10,511u<<20,513u<<20};
	for (size_t i=0;i<axes.size();++i) { CHECK(PackTerrainNormal(axes[i])==codes[i]); const auto decoded=UnpackTerrainNormal(codes[i]); REQUIRE(decoded); CHECK(decoded->x==axes[i].x); CHECK(decoded->y==axes[i].y); CHECK(decoded->z==axes[i].z); }
	CHECK_FALSE(PackTerrainNormal({0,0,0})); CHECK_FALSE(PackTerrainNormal({INFINITY,0,0})); CHECK_FALSE(PackTerrainNormal({0,NAN,0}));
	CHECK_FALSE(UnpackTerrainNormal(0)); CHECK_FALSE(UnpackTerrainNormal(1u<<30)); CHECK_FALSE(UnpackTerrainNormal(512));
	CHECK(PackTerrainNormal({std::numeric_limits<float>::max(),0,0})==511u);
	std::mt19937 random(906); std::uniform_real_distribution<float> sample(-1,1);
	for (int i=0;i<10000;++i) { const Vec3 n{sample(random),sample(random),sample(random)}; const auto packed=PackTerrainNormal(n); REQUIRE(packed); const auto decoded=UnpackTerrainNormal(*packed); REQUIRE(decoded); const double length=std::hypot(double(n.x),double(n.y),double(n.z)); CHECK(std::hypot(decoded->x-n.x/length,decoded->y-n.y/length,decoded->z-n.z/length)<=.002); CHECK(std::abs(std::hypot(double(decoded->x),double(decoded->y),double(decoded->z))-1)<=1e-6); }
}
TEST_CASE("W09-006 terrain CPU layout expands to accepted backend streams without hidden coordinate conversions")
{
	TerrainMesh terrain; terrain.vertices.resize(4); terrain.vertices[0].position={10,.25f,20}; terrain.vertices[1].position={11,.25f,20}; terrain.vertices[2].position={11,.25f,21}; terrain.vertices[3].position={10,.25f,21}; terrain.indices={0,2,1,0,3,2};
	for (auto &vertex:terrain.vertices) { vertex.uv={vertex.position.x,vertex.position.z}; vertex.tint={32,64,128,255}; vertex.material=42; }
	const auto descriptor=TerrainDescriptor(terrain); REQUIRE(descriptor); CHECK(Scene::ValidateMeshDescriptor(*descriptor)); CHECK(descriptor->indices==terrain.indices); CHECK(descriptor->positions.size()==4); CHECK(descriptor->bounds.min.x==10); CHECK(descriptor->bounds.max.x==11); CHECK(descriptor->bounds.min.y==.25f); CHECK(descriptor->bounds.max.z==21);
	CHECK(descriptor->uv0[0]==std::array<float,2>{10,20}); CHECK(descriptor->colours[0][0]==Approx(32.f/255)); CHECK(descriptor->colours[0][3]==1); CHECK(descriptor->company_mask[0]==0); CHECK(descriptor->normals[0].y==1); CHECK(terrain.vertices[0].material==42);
	const auto a=descriptor->positions[terrain.indices[0]],b=descriptor->positions[terrain.indices[1]],c=descriptor->positions[terrain.indices[2]]; CHECK((b.z-a.z)*(c.x-a.x)-(b.x-a.x)*(c.z-a.z)>0);
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); const auto handle=backend.Meshes()->Create(*descriptor,false); REQUIRE(handle); const auto info=backend.Meshes()->Info(handle.Value()); REQUIRE(info); CHECK(info.Value().vertex_stride==56); CHECK(info.Value().vertices==4); CHECK(info.Value().indices==6); CHECK(info.Value().index_width==Scene::IndexWidth::Bits16); REQUIRE(backend.Meshes()->Destroy(handle.Value())); REQUIRE(backend.Shutdown());
	auto bad=terrain; bad.indices[0]=4; CHECK_FALSE(TerrainDescriptor(bad)); bad=terrain; bad.vertices[0].position.x=NAN; CHECK_FALSE(TerrainDescriptor(bad)); bad=terrain; bad.vertices[0].uv[0]=INFINITY; CHECK_FALSE(TerrainDescriptor(bad)); bad=terrain; bad.vertices[0].normal=1u<<31; CHECK_FALSE(TerrainDescriptor(bad)); CHECK_FALSE(TerrainDescriptor({}));
}
