/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../world3d/picking/terrain_picker.h"
#include "../world3d/picking/static_pick_index.h"
#include "../world3d/picking/dynamic_pick_index.h"
#include <chrono>
#include <iostream>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Picking;
namespace {
constexpr auto WorldRoute=Backend::PointerRoute{Backend::PointerConsumer::World};
constexpr uint32_t ObjectCount=10000,SampleCount=1000,WarmupCount=128;
using Clock=std::chrono::steady_clock;
/** Flat unit tiles with distinct source keys,not one giant tile proxy. */
std::shared_ptr<const Landscape::TerrainMesh> FlatTerrain()
{
	auto mesh=std::make_shared<Landscape::TerrainMesh>();
	for(uint32_t id=0;id<ObjectCount;++id) {
		const float x=id%100,z=id/100;const auto start=uint32_t(mesh->vertices.size());
		mesh->vertices.insert(mesh->vertices.end(),{{{x,0,z}},{{x,0,z+1}},{{x+1,0,z+1}},{{x+1,0,z}}});
		mesh->indices.insert(mesh->indices.end(),{start,start+1,start+2,start,start+2,start+3});
		const Landscape::TerrainFace face{{RenderObjectCategory::Tile,id,9},id%100,id/100,false};mesh->faces.push_back(face);mesh->faces.push_back(face);
	}return mesh;
}
void Measure(const TerrainPicker &terrain,unsigned mode)
{
	const bool overlap=mode==3;StaticPickIndex statics(7);DynamicPickIndex dynamics(7);
	std::map<Landscape::ChunkKey,std::vector<PickBound>> chunks;std::vector<PickBound> actors;
	for(uint32_t id=0;id<ObjectCount;++id) {
		const uint32_t x=overlap?0:id%100,z=overlap?0:id/100;const bool moving=mode==1 || (mode>=2 && id%2);
		PickBound object{{moving?RenderObjectCategory::Vehicle:RenderObjectCategory::Object,id,9},moving?PickLayer::Vehicle:PickLayer::Structure,{{x+.3f,0,z+.3f},{x+.7f,1,z+.7f}},{x,z}};
		if(moving)actors.push_back(object);else chunks[{x/16,z/16}].push_back(object);
	}
	for(const auto &[key,objects]:chunks)REQUIRE(statics.Update(7,key,1,objects));REQUIRE(dynamics.Update(7,1,actors));
	REQUIRE(statics.Statistics().objects+dynamics.Statistics().objects==ObjectCount);
	const auto query=[&](const Ray3 &ray) {
		auto hits=terrain.Candidates(ray,WorldRoute);
		const auto fixed=statics.Candidates(ray,WorldRoute),moving=dynamics.Candidates(ray,WorldRoute);
		hits.insert(hits.end(),fixed.begin(),fixed.end());hits.insert(hits.end(),moving.begin(),moving.end());
		return SelectPick(hits,WorldRoute);
	};
	std::vector<uint64_t> samples;samples.reserve(SampleCount);uint64_t checksum=0;
	for(uint32_t run=0;run<WarmupCount+SampleCount;++run) {
		const uint32_t id=overlap?0:(run*7919)%ObjectCount,kind=run%8;const float offset=kind==1?.05f:.5f;
		const Ray3 ray{{kind==0?150.f:float(id%100)+offset,10,float(id/100)+offset},{0,-1,0}};
		const auto begin=Clock::now();const auto hit=query(ray);const auto elapsed=std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-begin).count();
		if(run>=WarmupCount)samples.push_back(elapsed);
		if(kind==0) {CHECK_FALSE(hit);continue;}
		REQUIRE(hit);const bool moving=mode==1 || (mode>=2 && (overlap || id%2));
		CHECK(hit->key.category==(kind==1?RenderObjectCategory::Tile:moving?RenderObjectCategory::Vehicle:RenderObjectCategory::Object));
		CHECK(hit->key.authoritative_id==(kind==1?id:overlap?1:id));CHECK(hit->key.generation==9);
		CHECK(hit->distance==(kind==1?10:9));CHECK(hit->point.y==(kind==1?0:1));CHECK(hit->normal.y==1);checksum+=hit->key.authoritative_id+1;
	}
	std::sort(samples.begin(),samples.end());const auto p95=samples[949];
	const std::array names{"static-spatial","dynamic-spatial","mixed-spatial","mixed-10000-overlap"};
	std::cout<<"W10-005 "<<nlohmann::json{{"fixture",names[mode]},{"objects",ObjectCount},{"static_objects",statics.Statistics().objects},{"dynamic_objects",dynamics.Statistics().objects},{"terrain_triangles",20000},{"warmups",WarmupCount},{"samples",samples.size()},{"median_ns",samples[499]},{"p95_ns",p95},{"max_ns",samples.back()},{"checksum",checksum},{"budget_ns",1000000}}.dump()<<'\n';
#ifdef NDEBUG
	INFO(names[mode]<<" p95 ns="<<p95);CHECK(p95<=1000000);
#endif
}
}
TEST_CASE("W10-005 merged CPU picking latency over ten thousand objects","[.world3d-pick-benchmark]")
{
	const auto terrain=TerrainPicker::Build(FlatTerrain());REQUIRE(terrain);
	for(unsigned mode=0;mode<4;++mode)Measure(*terrain,mode);
}
