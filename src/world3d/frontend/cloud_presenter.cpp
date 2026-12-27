/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file cloud_presenter.cpp */
#include "cloud_presenter.h"
#include "effect_volume.h"
#include <cmath>
#include <numbers>
namespace World3D::Frontend {
std::vector<SkyCloud> SkyClouds(double seconds,float x,float z,float reach,float width,float height) {
	const auto drift=SkyDrift(seconds);std::vector<SkyCloud> out;
	const auto cell=[](double v){return int(std::floor(v/SKY_CELL));};
	const float x0=std::max(x-reach,0.f),x1=std::min(x+reach,width),z0=std::max(z-reach,0.f),z1=std::min(z+reach,height);
	for(int i=cell(x0-drift[0]);i<=cell(x1-drift[0]);++i)for(int j=cell(z0-drift[1]);j<=cell(z1-drift[1]);++j) {
		uint32_t h=uint32_t(i&31)*374761393u+uint32_t(j&31)*668265263u+1013904223u;h=(h^(h>>13))*1274126177u;h^=h>>16;
		if((h&255u)>=140u)continue;
		const auto part=[&](unsigned shift){return float((h>>shift)&15u)/15.f;};
		const SkyCloud cloud{float((i+.5+(part(8)-.5)*.36)*SKY_CELL+drift[0]),float((j+.5+(part(12)-.5)*.36)*SKY_CELL+drift[1]),.55f+.85f*part(16),part(20)*2*std::numbers::pi_v<float>,(h>>24)%6u};
		if(cloud.x>=x0 && cloud.x<=x1 && cloud.z>=z0 && cloud.z<=z1)out.push_back(cloud);
	}
	return out;
}
Backend::Status CloudPresenter::Update(double seconds,Vec3 eye,float width,float height) {
	constexpr float REACH=170;
	if(!this->material) {
		Scene::MaterialDescriptor look;look.mode=Scene::MaterialMode::Transparent;look.roughness=1;look.own_light=true;look.sky_cloud=true;look.cast_shadows=false;
		const auto created=this->backend.Materials()->Create(look);if(!created)return created.GetError();this->material=created.Value();
	}
	std::array<size_t,SHAPES> used{};
	for(const auto &cloud:SkyClouds(seconds,eye.x,eye.z,REACH,width,height)) {
		auto &mesh=this->meshes[cloud.shape];auto &pool=this->objects[cloud.shape];
		if(!mesh){const auto created=this->backend.Meshes()->Create(*BuildSkyCloud(cloud.shape),false);if(!created)return created.GetError();mesh=created.Value();}
		Backend::ObjectDescriptor object;object.mesh=mesh;object.material=this->material;object.layer=Scene::RenderLayer::Effects;
		object.key={RenderObjectCategory::Effect,0xF0000000u+cloud.shape*0x1000000u+uint32_t(used[cloud.shape]),1};
		object.transform.translation={cloud.x,SKY_HEIGHT,cloud.z};object.transform.rotation={0,std::sin(cloud.turn/2),0,std::cos(cloud.turn/2)};object.transform.scale={cloud.size,cloud.size,cloud.size};
		if(used[cloud.shape]<pool.size()){const auto moved=this->backend.Objects()->Update(pool[used[cloud.shape]],object);if(!moved)return moved;}
		else {const auto created=this->backend.Objects()->Create(object);if(!created)return created.GetError();pool.push_back(created.Value());}
		++used[cloud.shape];
	}
	for(unsigned shape=0;shape<SHAPES;++shape)while(this->objects[shape].size()>used[shape]){const auto gone=this->backend.Objects()->Destroy(this->objects[shape].back());if(!gone)return gone;this->objects[shape].pop_back();}
	return Backend::Status::Ok();
}
void CloudPresenter::Clear() {
	for(auto &pool:this->objects){for(const auto object:pool)this->backend.Objects()->Destroy(object);pool.clear();}
	for(auto &mesh:this->meshes)if(mesh){this->backend.Meshes()->Destroy(mesh);mesh={};}
	if(this->material){this->backend.Materials()->Destroy(this->material);this->material={};}
}
}
