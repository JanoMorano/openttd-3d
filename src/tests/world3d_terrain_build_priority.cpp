/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/terrain_build_priority.h"
#include "../safeguards.h"
using namespace World3D::Landscape;
TEST_CASE("W09-015 terrain priority trace is camera visible nearest dirty tie margin then prefetch")
{
	TerrainBuildPriority queue; const std::array<TerrainBuildRequest,7> input{{{{0,0},1,TerrainJobBand::Prefetch,0,false},{{0,1},1,TerrainJobBand::Margin,0,true},{{1,0},1,TerrainJobBand::Visible,4,false},{{4,0},1,TerrainJobBand::Visible,4,true},{{2,0},1,TerrainJobBand::Visible,4,true},{{5,0},1,TerrainJobBand::Visible,1,false},{{3,3},1,TerrainJobBand::UnderCamera,9000,false}}};
	for (const auto &request:input) REQUIRE(queue.Upsert(request)); const std::array<ChunkKey,7> expected{{{3,3},{5,0},{2,0},{4,0},{1,0},{0,1},{0,0}}}; for (const auto key:expected) { const auto next=queue.Take(); REQUIRE(next); CHECK(next->key==key); } CHECK(queue.Size()==0); CHECK_FALSE(queue.Take());
}
TEST_CASE("W09-015 bounded prefetch cannot starve visible arrivals and retains deterministic best set")
{
	TerrainBuildPriority queue(64); for (uint32_t x=0;x<64;++x) REQUIRE(queue.Upsert({{x,0},1,TerrainJobBand::Prefetch,double(x),false}));
	for (uint32_t i=0;i<1000;++i) { const ChunkKey visible{100+i,1}; REQUIRE(queue.Upsert({visible,1,TerrainJobBand::Visible,100000,true})); for (uint32_t j=0;j<3;++j) queue.Upsert({{5000+i*3+j,0},1,TerrainJobBand::Prefetch,0,false}); const auto next=queue.Take(); REQUIRE(next); CHECK(next->key==visible); CHECK(queue.Size()<=64); }
	TerrainBuildPriority forward(64),reverse(64); for (uint32_t i=0;i<100;++i) { forward.Upsert({{i,0},1,TerrainJobBand::Prefetch,double(i),false}); reverse.Upsert({{99-i,0},1,TerrainJobBand::Prefetch,double(99-i),false}); } CHECK(forward.Size()==64); CHECK(reverse.Size()==64); for (uint32_t x=0;x<64;++x) { const auto a=forward.Take(),b=reverse.Take(); REQUIRE(a); REQUIRE(b); CHECK(a->key==ChunkKey{x,0}); CHECK(a->key==b->key); }
}
TEST_CASE("W09-015 revision updates deduplicate and invalid requests leave current scheduling intact")
{
	TerrainBuildPriority queue; REQUIRE(queue.Upsert({{0,0},10,TerrainJobBand::UnderCamera,0,true})); REQUIRE(queue.Upsert({{0,0},11,TerrainJobBand::Margin,4,false})); CHECK(queue.Size()==1); CHECK_FALSE(queue.Upsert({{0,0},10,TerrainJobBand::UnderCamera,0,true}));
	for (const auto request:std::array<TerrainBuildRequest,5>{{{{1,0},0,TerrainJobBand::Visible,0,false},{{1,0},1,TerrainJobBand(255),0,false},{{1,0},1,TerrainJobBand::Visible,-1,false},{{1,0},1,TerrainJobBand::Visible,INFINITY,false},{{1,0},1,TerrainJobBand::Visible,NAN,false}}}) CHECK_FALSE(queue.Upsert(request)); CHECK(queue.Size()==1); const auto next=queue.Take(); REQUIRE(next); CHECK(next->revision==11); CHECK(next->band==TerrainJobBand::Margin); CHECK(next->distance_squared==4); CHECK_FALSE(next->dirty);
	REQUIRE(queue.Upsert({{1,0},1,TerrainJobBand::Visible,1,false})); CHECK(queue.Remove({1,0})); CHECK_FALSE(queue.Remove({1,0})); CHECK(queue.Size()==0); CHECK_THROWS_AS(TerrainBuildPriority(63),std::invalid_argument); CHECK_THROWS_AS(TerrainBuildPriority(1025),std::invalid_argument);
}
