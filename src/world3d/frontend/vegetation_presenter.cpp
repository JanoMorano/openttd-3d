/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "vegetation_presenter.h"
#include "geometry_detail.h"
#include "catalog_presenter.h"
#include "../ui/scene.h"
#include "../picking/ray_geometry.h"
#include "../../3rdparty/nlohmann/json.hpp"
namespace World3D::Frontend {
namespace {
using Json=nlohmann::json;
void Require(bool value) { if(!value)throw std::runtime_error("invalid M1 vegetation bindings"); }
float Number(const Json &v,float low,float high) { Require(v.is_number());const float n=v.get<float>();Require(std::isfinite(n) && n>=low && n<=high);return n; }
std::array<float,3> Tint(const Json &v) { Require(v.is_array() && v.size()==3);return {Number(v[0],0,1),Number(v[1],0,1),Number(v[2],0,1)}; }
float Linear(uint8_t b) {const float v=b/255.f;return v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f);}
Vec3 Place(const Scene::InstanceDescriptor &i,Vec3 p) {
	const auto &m=i.transform;return {m[0]*p.x+m[1]*p.y+m[2]*p.z+m[3],m[4]*p.x+m[5]*p.y+m[6]*p.z+m[7],m[8]*p.x+m[9]*p.y+m[10]*p.z+m[11]};
}
}
Backend::Result<std::shared_ptr<const VegetationAppearance>> ReadVegetationAppearance(std::string_view mapping,std::array<std::string_view,3> packs)
{
	try {
		Require(mapping.size()<=65536);const auto json=Json::parse(mapping);
		Require(json.is_object() && json.size()==7 && json.at("schema_version")==1 && json.at("kind")=="m1-vegetation-bindings");
		const auto sha=json.at("source_sha256").get<std::string>();Require(sha.size()==64 && sha.find_first_not_of("0123456789abcdef")==std::string::npos);
		const std::array<std::string,5> families{"broadleaf","conifer","palm","cactus","toyland"};Require(json.at("families")==families);
		Require(json.at("types").is_array() && json.at("types").size()==41 && json.at("growth_scales").is_array() && json.at("growth_scales").size()==7 && json.at("growth_tints").is_array() && json.at("growth_tints").size()==7);
		auto out=std::make_shared<VegetationAppearance>();
		for(size_t i=0;i<41;++i) {
			const auto &row=json.at("types")[i];const uint8_t climate=i<12?0:i<20?1:i<32?2:3;
			Require(row.is_array() && row.size()==6 && row[0].is_number_integer() && row[0]==i && row[1].is_number_integer() && row[1]==climate && row[2].is_number_integer() && row[2]>=0 && row[2]<5);
			const auto family=row[2].get<uint8_t>();Require(i!=27 || family==3);
			out->types[i]={climate,family,Number(row[3],.5f,1.5f),Number(row[4],0,359),Tint(row[5])};
		}
		for(size_t i=0;i<7;++i){out->growth_scales[i]=Number(json.at("growth_scales")[i],.1f,1.5f);out->growth_tints[i]=Tint(json.at("growth_tints")[i]);}
		for(size_t lod=0;lod<3;++lod) {
			const auto pack=UI::ReadUiVoxelPack(packs[lod]);Require(bool(pack) && pack.Value().models.size()==10);
			for(size_t family=0;family<5;++family)for(size_t form=0;form<2;++form) {
				const auto id=families[family]+(form?"_dead":"_alive");const auto model=std::find_if(pack.Value().models.begin(),pack.Value().models.end(),[&](const auto &m){return m.id==id;});
				Require(model!=pack.Value().models.end() && model->bounds.min.y==0 && model->anchors.contains("root"));
				const auto anchor=model->anchors.at("root");Require(anchor.x==0 && anchor.y==0 && anchor.z==0);
				auto mesh=std::make_shared<Scene::MeshDescriptor>();mesh->bounds=model->bounds;mesh->indices=model->indices;
				for(const auto &v:model->vertices) {
					const auto &colour=pack.Value().palette[v.material].srgb;mesh->positions.push_back(v.position);mesh->normals.push_back(v.normal);mesh->uv0.push_back({0,0});
					mesh->colours.push_back({Linear(colour[0]),Linear(colour[1]),Linear(colour[2]),1});mesh->company_mask.push_back(0);
				}
				Require(Scene::ValidateMeshDescriptor(*mesh));out->models[family*2+form][lod]=std::move(mesh);
			}
		}
		// Native Arctic snowy crowns retain the original closed model and bark.
		for(size_t model=0;model<4;++model)for(size_t lod=0;lod<3;++lod){auto snow=std::make_shared<Scene::MeshDescriptor>(*out->models[model][lod]);for(size_t i=0;i<snow->positions.size();++i)if(snow->normals[i].y>.5f && snow->positions[i].y>snow->bounds.max.y*.35f)snow->colours[i]={Linear(229),Linear(237),Linear(238),1};out->models[10+model][lod]=std::move(snow);}
		for(auto &model:out->models) {
			const auto source=model;
			for(uint8_t quality=0;quality<4;++quality)for(uint8_t lod=0;lod<3;++lod) {
				uint8_t selected=lod;const auto budget=GeometryBudget(200,quality,lod);
				while(selected<2 && source[selected]->indices.size()/3>budget)++selected;
				// A closed coarsest volume is the structural floor; never drop faces to meet a cap.
				model[VegetationModelIndex(quality,lod)]=source[selected];
			}
		}
		return std::shared_ptr<const VegetationAppearance>(std::move(out));
	} catch(const std::exception &e){return Backend::Error(Backend::ErrorCategory::InvalidData,e.what());}
}
namespace {
/** Joins vertices of one cell of a grid. A face keeps a single point of its picture, so the palette still works. */
std::shared_ptr<const Scene::MeshDescriptor> Coarse(const Scene::MeshDescriptor &fine,size_t triangles) {
	for(unsigned cells=24;;cells=cells*3/4) {
		const auto &b=fine.bounds;const Vec3 extent{b.max.x-b.min.x,b.max.y-b.min.y,b.max.z-b.min.z};const float longest=std::max({extent.x,extent.y,extent.z});
		// A slim tree keeps at least two columns of cells, otherwise its crown would fall flat and vanish.
		const auto step=[&](float along){return along/std::max(2.f,std::round(cells*along/longest))*1.0001f;};const Vec3 size{step(extent.x),step(extent.y),step(extent.z)};
		using Cell=std::array<int,3>;struct Sum {Vec3 total;unsigned count=0;};std::map<Cell,Sum> sums;
		const auto cell=[&](Vec3 p){return Cell{int(std::floor((p.x-b.min.x)/size.x)),int(std::floor((p.y-b.min.y)/size.y)),int(std::floor((p.z-b.min.z)/size.z))};};
		for(const auto p:fine.positions){auto &s=sums[cell(p)];s.total={s.total.x+p.x,s.total.y+p.y,s.total.z+p.z};++s.count;}
		std::map<std::array<Cell,3>,std::pair<float,size_t>> faces; // Largest source face of each joined one.
		for(size_t i=0;i<fine.indices.size();i+=3) {
			const auto a=fine.positions[fine.indices[i]],q=fine.positions[fine.indices[i+1]],c=fine.positions[fine.indices[i+2]];std::array<Cell,3> key{cell(a),cell(q),cell(c)};
			if(key[0]==key[1] || key[1]==key[2] || key[0]==key[2])continue;
			std::rotate(key.begin(),std::ranges::min_element(key),key.end());
			const Vec3 u{q.x-a.x,q.y-a.y,q.z-a.z},v{c.x-a.x,c.y-a.y,c.z-a.z};const float area=std::hypot(u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x);
			auto &best=faces[key];if(area>best.first)best={area,i};
		}
		if((faces.size()+8>triangles && cells>3) || (faces.empty() && cells<24))continue;
		auto out=std::make_shared<Scene::MeshDescriptor>();if(faces.empty())return std::make_shared<const Scene::MeshDescriptor>(fine);
		for(const auto &[key,face]:faces) {
			std::array<float,2> uv{};std::array<float,4> colour{};for(size_t c=0;c<3;++c){const auto at=fine.indices[face.second+c];for(size_t k=0;k<2;++k)uv[k]+=fine.uv0[at][k]/3;colour=fine.colours[at];}
			for(const auto &corner:key) {
				const auto &s=sums.at(corner);const float n=float(s.count);const Vec3 p{s.total.x/n,s.total.y/n,s.total.z/n};if(out->positions.empty())out->bounds={p,p};
				out->bounds.min={std::min(out->bounds.min.x,p.x),std::min(out->bounds.min.y,p.y),std::min(out->bounds.min.z,p.z)};out->bounds.max={std::max(out->bounds.max.x,p.x),std::max(out->bounds.max.y,p.y),std::max(out->bounds.max.z,p.z)};
				out->indices.push_back(uint32_t(out->positions.size()));out->positions.push_back(p);out->normals.push_back({0,1,0});out->uv0.push_back(uv);out->colours.push_back(colour);out->company_mask.push_back(0);
			}
		}
		if(out->bounds.min.y>b.min.y+.02f) {
			// The trunk was thinner than a cell; four sides replace it, in the colour of its foot.
			size_t foot=0;for(size_t i=1;i<fine.indices.size();++i)if(fine.positions[fine.indices[i]].y<fine.positions[fine.indices[foot]].y)foot=i;
			const auto at=fine.indices[foot];const float limit=b.min.y+.05f*(b.max.y-b.min.y),top=out->bounds.min.y+size.y*.5f;Vec3 low=fine.positions[at],high=low;
			for(const auto p:fine.positions)if(p.y<=limit){low.x=std::min(low.x,p.x);low.z=std::min(low.z,p.z);high.x=std::max(high.x,p.x);high.z=std::max(high.z,p.z);}
			const std::array<Vec3,4> ring{{{low.x,0,low.z},{low.x,0,high.z},{high.x,0,high.z},{high.x,0,low.z}}};
			for(size_t side=0;side<4;++side) {
				const auto a=ring[side],q=ring[(side+1)%4];
				for(const Vec3 p:{Vec3{a.x,b.min.y,a.z},Vec3{q.x,b.min.y,q.z},Vec3{q.x,top,q.z},Vec3{a.x,b.min.y,a.z},Vec3{q.x,top,q.z},Vec3{a.x,top,a.z}}) {
					out->bounds.min={std::min(out->bounds.min.x,p.x),std::min(out->bounds.min.y,p.y),std::min(out->bounds.min.z,p.z)};out->bounds.max={std::max(out->bounds.max.x,p.x),std::max(out->bounds.max.y,p.y),std::max(out->bounds.max.z,p.z)};
					out->indices.push_back(uint32_t(out->positions.size()));out->positions.push_back(p);out->normals.push_back({0,1,0});out->uv0.push_back(fine.uv0[at]);out->colours.push_back(fine.colours[at]);out->company_mask.push_back(0);
				}
			}
		}
		return out;
	}
}
}
std::shared_ptr<const VegetationAppearance> CatalogVegetation(const VegetationAppearance &voxel,const Content::CatalogPack &pack)
{
	auto out=std::make_shared<VegetationAppearance>(voxel);out->by_type=true;out->models.assign(49,{});
	for(size_t slot=0;slot<out->models.size();++slot) {
		const size_t type=slot<41?slot:slot-29;const auto *model=pack.State("tree-"+std::to_string(type)+"/0");if(!model || model->body.Empty())return nullptr;
		auto fine=std::make_shared<Scene::MeshDescriptor>(CatalogDescriptor(model->body));
		// Trees stand anywhere on a tile, so their root moves from the picture's place to the middle.
		const float x=(fine->bounds.min.x+fine->bounds.max.x)/2,z=(fine->bounds.min.z+fine->bounds.max.z)/2,y=fine->bounds.min.y;
		for(auto &p:fine->positions)p={p.x-x,p.y-y,p.z-z};
		for(auto *p:{&fine->bounds.min,&fine->bounds.max})*p={p->x-x,p->y-y,p->z-z};
		if(slot>=41) {
			// Snow lies on the upper faces; they leave the picture for a plain white.
			const auto source=*fine;Scene::MeshDescriptor snow;snow.bounds=source.bounds;
			for(size_t i=0;i<source.indices.size();i+=3) {
				const auto a=source.positions[source.indices[i]],b=source.positions[source.indices[i+1]],c=source.positions[source.indices[i+2]];
				const Vec3 u{b.x-a.x,b.y-a.y,b.z-a.z},v{c.x-a.x,c.y-a.y,c.z-a.z},n{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};
				const bool white=n.y>.5f*std::hypot(n.x,n.y,n.z) && a.y>source.bounds.max.y*.35f;
				for(size_t k=0;k<3;++k){const auto at=source.indices[i+k];snow.indices.push_back(uint32_t(snow.positions.size()));snow.positions.push_back(source.positions[at]);snow.normals.push_back({0,1,0});snow.uv0.push_back(white?pack.white:source.uv0[at]);snow.colours.push_back(white?std::array<float,4>{Linear(229),Linear(237),Linear(238),1}:std::array<float,4>{1,1,1,1});snow.company_mask.push_back(0);}
			}
			*fine=std::move(snow);
		}
		const std::array<std::shared_ptr<const Scene::MeshDescriptor>,3> levels{fine,Coarse(*fine,350),Coarse(*fine,90)};
		for(uint8_t quality=0;quality<4;++quality)for(uint8_t lod=0;lod<3;++lod)out->models[slot][VegetationModelIndex(quality,lod)]=levels[lod];
	}
	return out;
}
std::optional<Landscape::TreeProxy> BuildVoxelVegetation(const Landscape::LandscapeChunkInput &input,uint8_t climate,const VegetationAppearance &art)
{
	if(climate>3)return {};
	std::map<RenderObjectKey,const Snapshot::VegetationRecord *> owners;
	for(const auto &v:input.Vegetation())if(v.x/16==input.Key().x && v.y/16==input.Key().y) {
		if(!v.tree_count || v.tree_count>4 || v.growth>6 || v.tree_type>=41 || art.types[v.tree_type].climate!=climate)return {};owners.emplace(v.key,&v);
	}
	// Only root coordinates/heights are reused, never candidate geometry, scale or colour.
	const auto roots=Landscape::BuildTreeProxy(input);if(!roots)return {};
	std::set<RenderObjectKey> snowy;if(climate==1)for(const auto &t:input.Terrain())if((t.tree_ground==Snapshot::TreeGroundClass::SnowOrDesert || t.tree_ground==Snapshot::TreeGroundClass::RoughSnow) && t.tree_density>=2)snowy.insert(t.key);
	Landscape::TreeProxy out;out.slots.resize(art.models.size()*4);
	for(size_t ordinal=0;ordinal<4;++ordinal)for(const auto &root:roots->slots[ordinal]) {
		const auto found=owners.find(root.object_id);if(found==owners.end())return {};const auto &v=*found->second;const auto &variant=art.types[v.tree_type];
		const uint8_t stage=ordinal+1==v.tree_count?v.growth:3;const size_t model=art.by_type?v.tree_type+(snowy.contains(v.key) && v.tree_type>=12 && v.tree_type<20?29:0):variant.family*2+(stage==6)+(snowy.contains(v.key)?10:0);if(model>=art.models.size())return {};const size_t group=model*4+ordinal;
		const float scale=(art.by_type?1:variant.scale)*art.growth_scales[stage],angle=(art.by_type?0:variant.yaw)*(3.14159265358979323846f/180),c=std::cos(angle)*scale,s=std::sin(angle)*scale;
		Scene::InstanceDescriptor instance;instance.object_id=v.key;
		instance.transform={c,0,s,root.transform[3],0,scale,0,root.transform[7],-s,0,c,root.transform[11]};
		for(size_t i=0;i<3;++i)instance.colour[i]=(art.by_type?1:variant.tint[i])*art.growth_tints[stage][i];out.slots[group].push_back(instance);
	}
	return out;
}
std::optional<Bounds3> VegetationBounds(const VegetationAppearance &art,size_t group,uint8_t lod,const Scene::InstanceDescriptor &instance)
{
	if(group>=art.models.size()*4 || lod>=art.models[group/4].size() || !art.models[group/4][lod])return {};
	for(float v:instance.transform)if(!std::isfinite(v))return {};
	const auto &b=art.models[group/4][lod]->bounds;Bounds3 out;
	for(size_t c=0;c<8;++c) {
		const auto p=Place(instance,{c&1?b.max.x:b.min.x,c&2?b.max.y:b.min.y,c&4?b.max.z:b.min.z});if(!IsFinite(p))return {};
		if(c==0)out={p,p};else{out.min={std::min(out.min.x,p.x),std::min(out.min.y,p.y),std::min(out.min.z,p.z)};out.max={std::max(out.max.x,p.x),std::max(out.max.y,p.y),std::max(out.max.z,p.z)};}
	}
	return out;
}
std::optional<VegetationHit> PickVoxelVegetation(const VegetationAppearance &art,const Landscape::TreeProxy &trees,uint8_t lod,const Ray3 &ray)
{
	if(lod>=art.models[0].size() || trees.slots.size()!=art.models.size()*4 || !Picking::ValidPickRay(ray))return {};
	std::optional<VegetationHit> out;
	for(size_t group=0;group<trees.slots.size();++group)for(const auto &instance:trees.slots[group]) {
		const auto bounds=VegetationBounds(art,group,lod,instance);if(!bounds || !Picking::RayBoundsEntry(ray,*bounds))continue;
		const auto &mesh=*art.models[group/4][lod];
		for(size_t i=0;i<mesh.indices.size();i+=3) {
			const auto hit=Picking::RayTriangle(ray,Place(instance,mesh.positions[mesh.indices[i]]),Place(instance,mesh.positions[mesh.indices[i+1]]),Place(instance,mesh.positions[mesh.indices[i+2]]));
			if(hit && (!out || hit->distance<out->distance))out=VegetationHit{instance.object_id,group%4,hit->distance};
		}
	}
	return out;
}
}
