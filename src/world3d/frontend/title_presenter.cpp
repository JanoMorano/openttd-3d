/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file title_presenter.cpp */
#include "title_presenter.h"
#include "title_letters.h"
#include <algorithm>
#include <cmath>
namespace World3D::Frontend {
namespace {
Scene::MeshDescriptor BuildTitle() {
	Scene::MeshDescriptor out;
	for(const auto &face:TITLE_FACES) {
		std::array<Vec3,3> p;
		for(unsigned i=0;i<3;++i)p[i]={-face.at[(2-i)*3]/1000.f,face.at[(2-i)*3+1]/1000.f,face.at[(2-i)*3+2]/1000.f}; // The picture turns left to right, see camera_matrices.h.
		for(const auto &v:p) {
			if(out.positions.empty())out.bounds={v,v};
			out.bounds.min={std::min(out.bounds.min.x,v.x),std::min(out.bounds.min.y,v.y),std::min(out.bounds.min.z,v.z)};out.bounds.max={std::max(out.bounds.max.x,v.x),std::max(out.bounds.max.y,v.y),std::max(out.bounds.max.z,v.z)};
			out.indices.push_back(uint32_t(out.positions.size()));out.positions.push_back(v);out.normals.push_back({0,1,0});out.uv0.push_back({0,0});out.company_mask.push_back(0);
			out.colours.push_back({face.colour[0]/65535.f,face.colour[1]/65535.f,face.colour[2]/65535.f,1});
		}
	}
	return out;
}
}
std::optional<Scene::RenderTransform> PlaceTitle(const CameraMatrices &camera,TitlePlace place) {
	constexpr float NEAR=.85f,TILT=-.12f; ///< Part of the way to the ground, and how far the letters stand up so that their tops are seen.
	const auto &v=camera.view.values;const auto &p=camera.projection.values;
	const Vec3 right{v[0],v[4],v[8]},up{v[1],v[5],v[9]},back{v[2],v[6],v[10]};
	const float above=(1-2*place.middle)/p[5]; // Tangent above the middle of the view.
	const Vec3 ray{up.x*above-back.x,up.y*above-back.y,up.z*above-back.z};
	if(ray.y>-.05f || camera.position.y<=0)return {};
	const float depth=std::min(NEAR*camera.position.y/-ray.y,200.f),screen=2*depth/p[5],size=screen*std::min(place.width/TITLE_WIDTH,place.height);
	const float c=std::cos(TILT/2),s=std::sin(TILT/2);
	/* Columns right, up and back of a rotation, as a quaternion. */
	const float m[3][3]={{right.x,up.x,back.x},{right.y,up.y,back.y},{right.z,up.z,back.z}};
	Quaternion q;const float trace=m[0][0]+m[1][1]+m[2][2];
	if(trace>0){const float r=std::sqrt(trace+1)*2;q={(m[2][1]-m[1][2])/r,(m[0][2]-m[2][0])/r,(m[1][0]-m[0][1])/r,r/4};}
	else {
		const int i=m[0][0]>m[1][1]?(m[0][0]>m[2][2]?0:2):(m[1][1]>m[2][2]?1:2),j=(i+1)%3,k=(i+2)%3;
		const float r=std::sqrt(1+m[i][i]-m[j][j]-m[k][k])*2;float e[3];e[i]=r/4;e[j]=(m[j][i]+m[i][j])/r;e[k]=(m[k][i]+m[i][k])/r;q={e[0],e[1],e[2],(m[k][j]-m[j][k])/r};
	}
	Scene::RenderTransform out;out.translation={camera.position.x+ray.x*depth,camera.position.y+ray.y*depth,camera.position.z+ray.z*depth};
	out.rotation={q.w*s+q.x*c,q.y*c+q.z*s,q.z*c-q.y*s,q.w*c-q.x*s};out.scale={size,size,size};return out;
}
Backend::Status TitlePresenter::Update(const CameraMatrices &camera,TitlePlace place) {
	const auto at=PlaceTitle(camera,place);if(!at){this->Clear();return Backend::Status::Ok();}
	if(!this->material) {
		Scene::MaterialDescriptor look;look.mode=Scene::MaterialMode::Transparent;look.roughness=1;look.own_light=true;look.cloud_shadow=true;
		const auto created=this->backend.Materials()->Create(look);if(!created)return created.GetError();this->material=created.Value();
	}
	if(!this->mesh){const auto created=this->backend.Meshes()->Create(BuildTitle(),false);if(!created)return created.GetError();this->mesh=created.Value();}
	Backend::ObjectDescriptor name;name.mesh=this->mesh;name.material=this->material;name.layer=Scene::RenderLayer::OpaqueObjects; // Counts as a building, which casts a shadow in every choice but Off.
	name.key={RenderObjectCategory::Object,0xFFFFFFF0u,1};name.transform=*at;
	if(this->object)return this->backend.Objects()->Update(this->object,name);
	const auto created=this->backend.Objects()->Create(name);if(!created)return created.GetError();this->object=created.Value();
	return Backend::Status::Ok();
}
void TitlePresenter::Clear() {
	if(this->object){this->backend.Objects()->Destroy(this->object);this->object={};}
	if(this->mesh){this->backend.Meshes()->Destroy(this->mesh);this->mesh={};}
	if(this->material){this->backend.Materials()->Destroy(this->material);this->material={};}
}
}
