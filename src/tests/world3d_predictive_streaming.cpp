/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/predictive_streaming.h"
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
namespace {
std::vector<VisibleChunk> Around(uint32_t x,uint32_t y)
{
	std::vector<VisibleChunk> out; for (uint32_t cy=y-1;cy<=y+1;++cy) for (uint32_t cx=x-1;cx<=x+1;++cx) out.push_back({{cx,cy},cx==x && cy==y,0}); return out;
}
}
TEST_CASE("W09-003 leading requests precede mandatory entry and stop hold never oscillates")
{
	PredictiveStreaming predictor; auto base=Around(5,5); Vec3 camera{88,10,88};
	CHECK_FALSE(predictor.Update(base,camera,{8,0,0},0,512,512));
	const auto early=predictor.Update(base,camera,{8.01f,0,0},.01,512,512); REQUIRE(early); CHECK(*early==ChunkKey{7,5});
	for (float x:{89.f,92.f,95.99f}) { camera.x=x; CHECK(predictor.Update(base,camera,{16,0,0},.01,512,512)==early); }
	camera.x=96; base=Around(6,5); CHECK(std::any_of(base.begin(),base.end(),[&](const auto &v) { return v.key==*early; })); CHECK(predictor.Update(base,camera,{16,0,0},.01,512,512)==ChunkKey{8,5});
	CHECK(predictor.Update(base,camera,{0,0,0},.25,512,512)==ChunkKey{8,5});
	CHECK(predictor.Update(base,camera,{.01f,0,0},.125,512,512)==ChunkKey{8,5});
	CHECK_FALSE(predictor.Update(base,camera,{0,0,0},.125,512,512));
	for (int i=0;i<1000;++i) CHECK_FALSE(predictor.Update(base,camera,{0,0,0},.016,512,512));
}
TEST_CASE("W09-003 one extra direction map edges resident limit and invalid inputs are exact")
{
	PredictiveStreaming predictor; auto base=Around(5,5); const Vec3 camera{88,1,88};
	CHECK(predictor.Update(base,camera,{16,0,16},0,512,512)==ChunkKey{7,5}); CHECK(predictor.Update(base,camera,{-16,0,0},0,512,512)==ChunkKey{3,5}); CHECK(predictor.Update(base,camera,{0,0,-16},0,512,512)==ChunkKey{5,3});
	CHECK(predictor.Update(base,camera,{0,0,16},0,512,512)==ChunkKey{5,7});
	std::reverse(base.begin(),base.end()); CHECK(predictor.Update(base,camera,{16,0,0},0,512,512)==ChunkKey{7,5});
	auto edge=Around(1,1); CHECK_FALSE(predictor.Update(edge,{24,0,24},{-16,0,0},0,48,48));
	std::vector<VisibleChunk> full; for (uint32_t y=0;y<16;++y) for (uint32_t x=0;x<16;++x) full.push_back({{x,y},true,0});
	CHECK_FALSE(predictor.Update(full,camera,{16,0,0},0,512,512)); CHECK_FALSE(predictor.Update({},camera,{16,0,0},0,512,512));
	CHECK_THROWS_AS(PredictiveStreaming(63),std::invalid_argument); CHECK_THROWS_AS(PredictiveStreaming(1025),std::invalid_argument);
	CHECK_NOTHROW(PredictiveStreaming(64)); CHECK_NOTHROW(PredictiveStreaming(1024));
	CHECK_THROWS_AS(predictor.Update(base,camera,{NAN,0,0},0,512,512),std::invalid_argument); CHECK_THROWS_AS(predictor.Update(base,camera,{16,0,0},-1,512,512),std::invalid_argument);
	CHECK_THROWS_AS(predictor.Update(base,camera,{16,0,0},0,0,512),std::invalid_argument);
	base.push_back(base.front()); CHECK_THROWS_AS(predictor.Update(base,camera,{16,0,0},0,512,512),std::invalid_argument);
}
