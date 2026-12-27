/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/terrain_picker.h"
#include "../world3d/picking/static_pick_index.h"
#include "../world3d/picking/dynamic_pick_index.h"
#include "../world3d/landscape/terrain_mesher.h"
#include <random>
#include <iostream>
#include <limits>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Picking;
namespace {
struct Precise {long double x,y,z;};
Precise ToPrecise(Vec3 p) {return {p.x,p.y,p.z};}
Precise operator-(Precise a,Precise b) {return {a.x-b.x,a.y-b.y,a.z-b.z};}
Precise operator+(Precise a,Precise b) {return {a.x+b.x,a.y+b.y,a.z+b.z};}
Precise operator*(Precise a,long double b) {return {a.x*b,a.y*b,a.z*b};}
long double Dot(Precise a,Precise b) {return a.x*b.x+a.y*b.y+a.z*b.z;}
Precise Cross(Precise a,Precise b) {return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
Vec3 Rounded(Precise p) {return {float(p.x),float(p.y),float(p.z)};}
struct OracleHit {double distance;Vec3 point,normal;};
/* Independent plane intersection,then oriented triangle areas; no BVH or
 * production Moller-Trumbore/slab helper is used by the reference oracle. */
std::optional<OracleHit> TriangleOracle(const Ray3 &ray,Vec3 av,Vec3 bv,Vec3 cv) {
	const auto a=ToPrecise(av),b=ToPrecise(bv),c=ToPrecise(cv),origin=ToPrecise(ray.origin),direction=ToPrecise(ray.direction);
	const auto ab=b-a,ac=c-a,normal=Cross(ab,ac);const auto denominator=Dot(normal,direction);
	if(denominator>=-1e-12L)return {};
	const auto distance=Dot(normal,a-origin)/denominator;if(distance<0 || distance>4096)return {};
	const auto point=origin+direction*distance;const auto squared=Dot(normal,normal);
	const auto u=Dot(Cross(point-a,ac),normal)/squared,v=Dot(Cross(ab,point-a),normal)/squared;
	if(u< -1e-12L || v< -1e-12L || 1-u-v< -1e-12L)return {};
	return OracleHit{double(distance),Rounded(point),Rounded(normal*(1/std::sqrt(squared)))};
}
std::optional<OracleHit> BoxOracle(const Ray3 &ray,const Bounds3 &box) {
	const std::array<long double,3> origin{ray.origin.x,ray.origin.y,ray.origin.z},direction{ray.direction.x,ray.direction.y,ray.direction.z};
	const std::array<long double,3> minimum{box.min.x,box.min.y,box.min.z},maximum{box.max.x,box.max.y,box.max.z};
	long double entry=-INFINITY,exit=INFINITY;unsigned entry_axis=0;
	for(unsigned axis=0;axis<3;++axis) {
		if(direction[axis]==0) {if(origin[axis]<minimum[axis] || origin[axis]>maximum[axis])return {};continue;}
		const auto a=(minimum[axis]-origin[axis])/direction[axis],b=(maximum[axis]-origin[axis])/direction[axis];
		const auto near=std::min(a,b),far=std::max(a,b);
		if(near>entry) {entry=near;entry_axis=axis;}exit=std::min(exit,far);
	}
	if(entry>exit || exit<0 || entry>4096)return {};
	const auto distance=std::max(0.0L,entry);Vec3 normal{-ray.direction.x,-ray.direction.y,-ray.direction.z};
	if(entry>=0) {normal={};const float value=direction[entry_axis]>0?-1:1;if(entry_axis==0)normal.x=value;else if(entry_axis==1)normal.y=value;else normal.z=value;}
	return OracleHit{double(distance),Rounded(ToPrecise(ray.origin)+ToPrecise(ray.direction)*distance),normal};
}
std::optional<PickResult> ChooseOracle(const std::vector<PickResult> &hits) {
	if(hits.empty())return {};
	const auto nearest=std::min_element(hits.begin(),hits.end(),[](const auto &a,const auto &b){return a.distance<b.distance;})->distance;
	const PickResult *winner=nullptr;
	const auto score=[](const PickResult &hit){return std::tuple{-int(hit.layer),hit.key,hit.subobject,hit.tile,hit.distance};};
	for(const auto &hit:hits)if(hit.distance<=nearest+1e-5 && (!winner || score(hit)<score(*winner)))winner=&hit;
	return *winner;
}
struct PropertyScene {
	std::shared_ptr<Landscape::TerrainMesh> mesh;
	std::optional<TerrainPicker> terrain;
	std::vector<PickBound> fixed,moving;
	StaticPickIndex statics{7};DynamicPickIndex dynamics{7};
	PropertyScene() {
		std::vector<Snapshot::TerrainRecord> tiles;constexpr uint8_t slopes[]{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,23,27,29,30};
		for(uint32_t y=1;y<=8;++y)for(uint32_t x=1;x<=8;++x) {Snapshot::TerrainRecord tile;tile.key={RenderObjectCategory::Tile,y*16+x,7};tile.x=x;tile.y=y;tile.base_height=4;tile.slope=slopes[(x+y*8)%19];tile.tile_class=Snapshot::TileClass::Clear;tiles.push_back(tile);}
		const auto built=Landscape::BuildTerrain(tiles,{0,0},16,16);REQUIRE(built);this->mesh=std::make_shared<Landscape::TerrainMesh>(*built);this->terrain=TerrainPicker::Build(this->mesh);REQUIRE(this->terrain);
		std::mt19937 random(0x57a016);const auto quarter=[&]{return float(random()%64)*.25f;};
		for(uint32_t i=0;i<120;++i) {
			const float x=quarter(),z=quarter(),y=1+float(random()%4)*.25f,width=.25f+float(random()%4)*.25f;
			const auto category=std::array{RenderObjectCategory::House,RenderObjectCategory::Industry,RenderObjectCategory::Tile,RenderObjectCategory::Station,RenderObjectCategory::Object}[i%5];
			this->fixed.push_back({{category,i,100+i},i%5==2?PickLayer::Infrastructure:i%5==3?PickLayer::Device:PickLayer::Structure,{{x,y,z},{x+width,y+.75f,z+width}},{uint32_t(x),uint32_t(z)},i%3,i%11!=0,i%13!=0});
		}
		this->fixed[0]={{RenderObjectCategory::House,0,100},PickLayer::Structure,{{9,1,9},{10,2,10}},{9,9}};
		for(uint32_t i=0;i<48;++i) {const float x=quarter(),z=quarter();this->moving.push_back({{RenderObjectCategory::Vehicle,i,300+i},PickLayer::Vehicle,{{x,3,z},{x+.75f,4,z+.75f}},{uint32_t(x),uint32_t(z)},i%3,i%11!=0,i%13!=0});}
		this->moving.push_back({{RenderObjectCategory::Effect,100,400},PickLayer::Gizmo,this->fixed[0].bounds,{9,9}});
		this->fixed.push_back({{RenderObjectCategory::Object,1000,500},PickLayer::Structure,{{1,0,0},{2,1,1}},{1,0}});
		this->fixed.push_back({{RenderObjectCategory::Object,1001,501},PickLayer::Device,{{1.0000075f,0,0},{2,1,1}},{1,0}});
		this->moving.push_back({{RenderObjectCategory::Vehicle,1000,502},PickLayer::Vehicle,{{1.000015f,0,0},{2,1,1}},{1,0}});
		REQUIRE(this->statics.Update(7,{0,0},1,this->fixed));REQUIRE(this->dynamics.Update(7,1,this->moving));
	}
	std::vector<PickCandidate> Accelerated(const Ray3 &ray,Backend::PointerRoute route,bool debug,bool dynamic=true) const {
		auto hits=this->terrain->Candidates(ray,route);const auto statics=this->statics.Candidates(ray,route);hits.insert(hits.end(),statics.begin(),statics.end());
		if(dynamic) {const auto moving=this->dynamics.Candidates(ray,route,debug);hits.insert(hits.end(),moving.begin(),moving.end());}return hits;
	}
	std::optional<PickResult> Brute(const Ray3 &ray,Backend::PointerRoute route,bool debug) const {
		if(route.consumer!=Backend::PointerConsumer::World)return {};std::vector<PickResult> hits;
		for(uint32_t face=0;face<this->mesh->faces.size();++face) {
			const auto &mesh=*this->mesh;const auto hit=TriangleOracle(ray,mesh.vertices[mesh.indices[face*3]].position,mesh.vertices[mesh.indices[face*3+1]].position,mesh.vertices[mesh.indices[face*3+2]].position);
			if(hit) {const auto &owner=mesh.faces[face];hits.push_back({owner.owner,PickLayer::Terrain,hit->distance,hit->point,hit->normal,{owner.x,owner.y},face});}
		}
		for(const auto *objects:{&this->fixed,&this->moving}) {
			for(const auto &object:*objects)if(object.visible && object.interactive && (object.key.category!=RenderObjectCategory::Effect || debug)) {
				if(const auto hit=BoxOracle(ray,object.bounds))hits.push_back({object.key,object.layer,hit->distance,hit->point,hit->normal,object.tile,object.subobject});
			}
		}
		return ChooseOracle(hits);
	}
};
}
TEST_CASE("W10-016 ten thousand seeded composed picks match independent long double geometry oracle") {
	PropertyScene scene;std::mt19937 random(0x57a016);const auto coordinate=[&]{return float(int(random()%161)-16)*.125f;};
	unsigned nohit=0,terrain=0,statics=0,vehicles=0,effects=0,gui=0;
	for(unsigned i=0;i<10000;++i) {
		const unsigned mode=i%10;Ray3 ray;
		switch(mode) {
			case 0:ray={{coordinate(),10,coordinate()},{0,-1,0}};break;
			case 1:ray={{coordinate(),12,coordinate()},{0,1,0}};break;
			case 2:ray={{9.5f,1.5f,9.5f},{1,0,0}};break;
			case 3:ray={{0,.5f,.5f},{1,0,0}};break;
			case 4: {const auto &box=scene.moving[i%48].bounds;ray={{(box.min.x+box.max.x)*.5f,12,(box.min.z+box.max.z)*.5f},{0,-1,0}};break;}
			case 5:ray={{float(1+random()%8),10,float(1+random()%8)+.5f},{0,-1,0}};break;
			case 6:ray={{-2,1,1.5f},{1,0,0}};break;
			case 8:ray={{-4095,.5f,.5f},{1,0,0}};break;
			case 9:ray={{-4096,.5f,.5f},{1,0,0}};break;
			default: {ray.origin={coordinate(),10,coordinate()};const Vec3 target{coordinate(),float(random()%32)*.125f,coordinate()};const auto delta=ToPrecise(target)-ToPrecise(ray.origin);ray.direction=Rounded(delta*(1/std::sqrt(Dot(delta,delta))));break;}
		}
		const Backend::PointerRoute route{i%37==0?Backend::PointerConsumer::Window:Backend::PointerConsumer::World};const bool debug=i%2==0;
		CAPTURE(i,mode,ray.origin.x,ray.origin.y,ray.origin.z,debug);REQUIRE(ValidPickRay(ray));
		const auto expected=scene.Brute(ray,route,debug),actual=SelectPick(scene.Accelerated(ray,route,debug),route);REQUIRE(actual.has_value()==expected.has_value());
		if(!actual) {if(route.consumer==Backend::PointerConsumer::World)++nohit;else ++gui;continue;}
		REQUIRE(actual->key==expected->key);REQUIRE(actual->layer==expected->layer);REQUIRE(actual->tile==expected->tile);REQUIRE(actual->subobject==expected->subobject);
		REQUIRE(actual->distance==Approx(expected->distance).margin(1e-5));
		for(const auto [a,b]:std::array{std::pair{actual->point.x,expected->point.x},std::pair{actual->point.y,expected->point.y},std::pair{actual->point.z,expected->point.z},std::pair{actual->normal.x,expected->normal.x},std::pair{actual->normal.y,expected->normal.y},std::pair{actual->normal.z,expected->normal.z}})REQUIRE(a==Approx(b).margin(1e-5));
		if(actual->layer==PickLayer::Terrain)++terrain;else if(actual->key.category==RenderObjectCategory::Vehicle)++vehicles;else if(actual->key.category==RenderObjectCategory::Effect)++effects;else ++statics;
	}
	CHECK(nohit>=100);CHECK(terrain>=10);CHECK(statics>=10);CHECK(vehicles>=10);CHECK(effects>=10);CHECK(gui>0);
	std::cout<<"W10-016 rays=10000 nohit="<<nohit<<" terrain="<<terrain<<" static="<<statics<<" vehicle="<<vehicles<<" effect="<<effects<<" gui="<<gui<<" precision_bits="<<std::numeric_limits<long double>::digits<<"\n";
}
TEST_CASE("W10-016 independent oracle detects omitted dynamics and lossy local winner mutation") {
	PropertyScene scene;const Backend::PointerRoute route{Backend::PointerConsumer::World};
	const auto &box=scene.moving[1].bounds;const Ray3 vehicle{{(box.min.x+box.max.x)*.5f,12,(box.min.z+box.max.z)*.5f},{0,-1,0}};
	const auto expected=scene.Brute(vehicle,route,false);REQUIRE(expected);REQUIRE(expected->key.category==RenderObjectCategory::Vehicle);
	const auto omitted=SelectPick(scene.Accelerated(vehicle,route,false,false),route);CHECK((!omitted || omitted->key!=expected->key));
	const Ray3 chain{{0,.5f,.5f},{1,0,0}};const auto correct=scene.Brute(chain,route,false);REQUIRE(correct);CHECK(correct->key.authoritative_id==1001);
	std::vector<PickCandidate> local;for(const auto &hit:{scene.terrain->Cast(chain,route),scene.statics.Cast(chain,route),scene.dynamics.Cast(chain,route)})if(hit)local.push_back({*hit});
	const auto lossy=SelectPick(local,route);REQUIRE(lossy);CHECK(lossy->key!=correct->key);
}
