/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/chunk_coordinates.h"
#include <random>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
TEST_CASE("W09-001 signed camera chunks floor independently of resident map keys")
{
	static_assert(std::is_same_v<ChunkKey,Snapshot::ChunkAddress>);
	for (const auto [position,expected]:std::array<std::pair<float,int32_t>,7>{{{-16.001f,-2},{-16,-1},{-.001f,-1},{0,0},{15.999f,0},{16,1},{32,2}}}) {
		const auto chunk=CameraChunk({position,4,position}); REQUIRE(chunk); CHECK(chunk->x==expected); CHECK(chunk->y==expected);
	}
	CHECK_FALSE(CameraChunk({INFINITY,0,0})); CHECK_FALSE(CameraChunk({0,NAN,0})); CHECK_FALSE(CameraChunk({std::numeric_limits<float>::max(),0,0}));
	std::mt19937 random(901); std::uniform_real_distribution<float> sample(-100000,100000);
	for (int i=0;i<10000;++i) { const float x=sample(random),z=sample(random); const auto c=CameraChunk({x,0,z}); REQUIRE(c); CHECK(c->x==std::floor(double(x)/16)); CHECK(c->y==std::floor(double(z)/16)); }
}
TEST_CASE("W09-001 half open core apron and map void have exact unique tile ownership")
{
	const auto last=BuildChunkBounds({1,0},17,17); REQUIRE(last); CHECK(last->core==TileBounds{16,0,17,16}); CHECK(last->apron==TileBounds{15,-1,18,17});
	CHECK(last->core.Contains(16,15)); CHECK_FALSE(last->core.Contains(17,15)); CHECK(last->apron.Contains(17,-1)); CHECK(IsVoidNeighbor(17,-1,17,17)); CHECK_FALSE(IsVoidNeighbor(16,16,17,17));
	CHECK_FALSE(BuildChunkBounds({2,0},17,17)); CHECK_FALSE(BuildChunkBounds({0,0},0,17)); CHECK_FALSE(BuildChunkBounds({UINT32_MAX,0},UINT32_MAX,17));
	CHECK_FALSE(TileOwner(-1,0,17,17)); CHECK_FALSE(TileOwner(0,17,17,17)); CHECK_FALSE(TileOwner(0,0,0,17));
	const std::array<uint32_t,7> extents{1,15,16,17,31,33,64};
	for (uint32_t width:extents) for (uint32_t height:extents) {
		std::vector<ChunkBounds> cores;
		for (uint32_t cy=0;cy<(height+15)/16;++cy) for (uint32_t cx=0;cx<(width+15)/16;++cx) { const auto bounds=BuildChunkBounds({cx,cy},width,height); REQUIRE(bounds); cores.push_back(*bounds); CHECK(bounds->apron==TileBounds{bounds->core.x0-1,bounds->core.y0-1,bounds->core.x1+1,bounds->core.y1+1}); }
		for (int64_t y=-1;y<=height;++y) for (int64_t x=-1;x<=width;++x) {
			const bool inside=x>=0 && y>=0 && x<width && y<height; const auto owner=TileOwner(x,y,width,height); CHECK(bool(owner)==inside); CHECK(IsVoidNeighbor(x,y,width,height)==!inside);
			size_t count=0; for (const auto &bounds:cores) count+=bounds.core.Contains(x,y); CHECK(count==(inside?1:0));
			if (inside) { REQUIRE(owner); CHECK(owner->x==uint64_t(x)/16); CHECK(owner->y==uint64_t(y)/16); }
		}
	}
	const auto wide=BuildChunkBounds({(UINT32_MAX-1)/16,0},UINT32_MAX,1); REQUIRE(wide); CHECK(wide->core.x1==UINT32_MAX); CHECK(wide->apron.x1==int64_t(UINT32_MAX)+1);
}
