/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file catalog_presenter.cpp Selection and placement of approved catalog structures. */
#include "catalog_presenter.h"
#include "catalog_infrastructure.h"
#include "../../3rdparty/fmt/format.h"
#include "../coordinate.h"
#include "../snapshot/content_hash.h"
#include <algorithm>
#include <bit>
#include <set>
namespace World3D::Frontend {
namespace {
/** The authored slab under a building is one native pixel thick; its top is where the building stands. */
constexpr float SLAB=1.f/32;
/** Floors drawn into a building lie just above its slab; in one plane with it they would flicker. */
constexpr float HAIR=1.f/512;
/** Pavement of stations and yards lies just above the terrain. */
constexpr float LIFT=1.f/128;
/** Platforms and shores keep their height under a low bridge. */
constexpr float FLOOR=.1f;
float Squeeze(float y,float part) {return y>FLOOR?FLOOR+(y-FLOOR)*part:y;}
void Include(Bounds3 &bounds,Vec3 p) {
	bounds.min={std::min(bounds.min.x,p.x),std::min(bounds.min.y,p.y),std::min(bounds.min.z,p.z)};
	bounds.max={std::max(bounds.max.x,p.x),std::max(bounds.max.y,p.y),std::max(bounds.max.z,p.z)};
}
uint32_t Vertex(Scene::MeshDescriptor &mesh,Vec3 p,std::array<float,2> uv) {
	if(mesh.positions.empty())mesh.bounds={p,p};
	Include(mesh.bounds,p);
	mesh.positions.push_back(p);mesh.normals.push_back({0,1,0});mesh.uv0.push_back(uv);mesh.colours.push_back({1,1,1,1});mesh.company_mask.push_back(0);
	return uint32_t(mesh.positions.size()-1);
}
template <typename F> void Append(Scene::MeshDescriptor &out,const Content::CatalogMesh &mesh,F &&place) {
	std::vector<uint32_t> local(mesh.vertices.size(),UINT32_MAX);out.indices.reserve(out.indices.size()+mesh.indices.size());
	for(const auto index:mesh.indices) {
		if(local[index]==UINT32_MAX)local[index]=Vertex(out,place(mesh.vertices[index].position),mesh.vertices[index].uv);
		out.indices.push_back(local[index]);
	}
}
}
Scene::MeshDescriptor CatalogDescriptor(const Content::CatalogMesh &mesh) {
	Scene::MeshDescriptor out;Append(out,mesh,[](Vec3 p){return p;});return out;
}
uint8_t CatalogCompanyPalette(const Snapshot::PresentationState &state,uint8_t owner) {
	const auto at=std::ranges::find(state.companies,owner,&Snapshot::CompanyColours::id);
	return at!=state.companies.end() && at->colour<16?uint8_t(at->colour+1):0;
}
std::string CatalogIndustryState(const Snapshot::StructureRecord &s) {
	const unsigned gfx=s.industry_gfx,frame=s.animation_frame;
	const auto tile=[&](unsigned id,unsigned variant){return fmt::format("industry-tile-{}/{}",id,variant);};
	if(gfx==1 || gfx==88)return fmt::format("industry/{}/{}",gfx,frame&3); // The only tiles whose native picture follows the frame directly.
	if(s.construction_state!=3)return fmt::format("industry/{}/{}",gfx,s.construction_state);
	switch(gfx) {
		case 10:return tile(10,frame>=1 && frame<=6?frame+1:0); // Sparks of the power station.
		// The oil well shares its pumping positions among three tiles, exactly as the catalog offers them.
		case 30:return (frame&3)==0?tile(29,0):tile(30,frame&3);
		case 31:return tile(31,(frame&3)==0 || (frame&3)==3?0:1);
		case 32:return (frame&3)==3?tile(29,0):tile(30,3-(frame&3));
		case 143:return tile(143,frame<10?0:frame<23?3:frame<30?4:frame<47?5:frame<49?6:7); // Steps of the toy press.
		case 165: { // The digger moves forward and back in a cycle of fourteen frames.
			constexpr uint8_t reach[14]{0,0,0,0,2,4,6,8,10,9,7,5,3,1};const unsigned x=reach[frame%14];return tile(165,x<2?0:x<6?1:x<9?2:3);
		}
		case 174:return tile(174,frame<10?0:frame<26?2:frame<52?3:frame<84?4:5); // Steps of the sugar sieve.
		default:return fmt::format("industry/{}/3",gfx);
	}
}
std::optional<std::string> CatalogStructureState(const Snapshot::StructureRecord &s) {
	using S=Snapshot::StructureClass;
	const unsigned way=s.orientation;
	switch(s.kind) {
		case S::House:return s.construction_state<4 && way<4?std::optional(fmt::format("house/{}/{}/{}",s.type_id,way,s.construction_state==2?3:s.construction_state)):std::nullopt;
		case S::Industry:return CatalogIndustryState(s);
		case S::Object:return fmt::format("object-{}/0",s.type_id==4?4+std::min<unsigned>(s.animation_frame,4):s.type_id);
		case S::RailDepot:return fmt::format("rail-depot-{}/0",way);
		case S::RoadDepot:return fmt::format("road-depot-{}/0",way);
		case S::ShipDepot:return fmt::format("ship-depot-{}/0",s.type_id*4+way);
		case S::Lock:return fmt::format("lock-{}/0",s.type_id*4+way);
		case S::Airport:return fmt::format("airport-tile-{}/{}",way,way==31 || way==51 || way==52?s.animation_frame%12:way==39 || way==73?s.animation_frame&3:0);
		case S::Station:switch(s.type_id) {
			case 0:return fmt::format("rail-station-{}/0",way);
			case 2:return fmt::format("truck-stop-{}/0",way);
			case 3:return fmt::format("bus-stop-{}/0",way);
			case 4:return "oilrig-station-0/0";
			case 5:return fmt::format("dock-{}/0",way);
			case 6:return "buoy-0/0";
			case 7:return fmt::format("rail-waypoint-{}/0",way);
			case 8:return fmt::format("road-waypoint-{}/0",way>=4?way-4:way);
			default:return {};
		}
		default:return {};
	}
}
std::optional<std::vector<CatalogStructures::Part>> CatalogStructures::Read(const Snapshot::ChunkDomains &chunk,Snapshot::ChunkAddress address,const Content::CatalogPack &pack,uint32_t width,uint32_t height) const {
	using S=Snapshot::StructureClass;
	std::vector<Part> out;
	for(const auto &s:*chunk.structures) {
		if(s.x/16!=address.x || s.y/16!=address.y || s.kind==S::None || s.kind==S::TunnelPortal)continue;
		const auto tile=std::ranges::find_if(*chunk.terrain,[&](const auto &t){return t.x==s.x && t.y==s.y;});
		const auto rail=std::ranges::find_if(*chunk.infrastructure,[&](const auto &f){return f.x==s.x && f.y==s.y;});
		if(!s.key.IsValid() || tile==chunk.terrain->end())return {};
		const auto state=CatalogStructureState(s);const auto *model=state?pack.State(*state):nullptr;
		if(!model)return {}; // Every base structure has one; NewGRF adds others only through their base substitutes.
		Part p;p.key=s.key;p.tile=tile->key;p.model=model;p.x=s.x;p.y=s.y;p.width=std::max<uint8_t>(s.footprint_x,1);p.length=std::max<uint8_t>(s.footprint_y,1);
		const float base=WorldTransform::TileCorner(s.x,s.y,tile->base_height,0,0).y;p.low=p.top=base;
		const bool house=s.kind==S::House,industry=s.kind==S::Industry,object=s.kind==S::Object;
		const bool afloat=tile->water!=Snapshot::WaterClass::Unknown;
		if(house || industry || object) {
			// A larger building levels all its tiles.
			for(uint32_t y=s.y;y<s.y+p.length;++y)for(uint32_t x=s.x;x<s.x+p.width;++x)if(const auto t=std::ranges::find_if(*chunk.terrain,[&](const auto &v){return v.x==x && v.y==y;});t!=chunk.terrain->end())
				for(uint8_t c=0;c<4;++c)p.top=std::max(p.top,WorldTransform::TileCorner(x,y,t->base_height,t->slope,c).y);
			p.low=p.top; // The side of a levelled tile belongs to the terrain; drawn twice in one plane it would flicker.
			p.slab=house || (industry && !afloat) || (object && s.type_id==2);
			// Stage two stands on the bare site; a site drawn in one piece takes the slab of the finished house.
			if(house && (s.construction_state==2 || model->ground.Empty()))for(const unsigned stage:{1,3})
				if(const auto *other=pack.State(fmt::format("house/{}/{}/{}",s.type_id,s.orientation,stage));!p.bare && other && !other->ground.Empty())p.bare=other;
			p.ground=p.slab && (p.bare || !model->ground.Empty());
			p.top+=p.ground?SLAB:LIFT;
			if(p.ground)p.lift=model->ground.Empty()?LIFT:HAIR;
			if(industry && pack.recoloured[s.industry_gfx*4+(s.industry_gfx==1 || s.industry_gfx==88?s.animation_frame&3:s.construction_state&3)])p.fixed_palette=uint8_t(1+(s.random_colour&15));
			if(object)p.owner=s.owner;
		} else {
			p.owner=s.owner;p.whole=s.kind==S::ShipDepot;
			const bool shore=s.kind==S::Lock || s.kind==S::ShipDepot || (s.kind==S::Station && s.type_id>=4 && s.type_id<=6);
			if(!shore) {
				const auto surface=TileSurface::Of(*tile,rail==chunk.infrastructure->end()?nullptr:&*rail,width,height);if(!surface)return {};
				for(const auto [x,z]:{std::pair{0.f,0.f},{1.f,0.f},{0.f,1.f},{1.f,1.f}})p.top=std::max(p.top,surface->Height(x,z));
			}
			if(s.kind==S::Airport){p.ground=true;p.top+=LIFT;}
			if(!model->track.Empty() && rail!=chunk.infrastructure->end() && !rail->rail_bits) {
				// The game lays rails on platforms; under roofs and at waypoints they belong to the building.
				const bool along=s.orientation%2==0;
				p.track=pack.State(fmt::format("rail-{}-{}/0",std::min<unsigned>(rail->rail_type,3),along?1:2));
			}
		}
		if(!house && !industry && !object && rail!=chunk.infrastructure->end() && rail->overhead.start!=UINT32_MAX && !model->body.Empty()) {
			// The game lets the lowest bridges so close to a building that its roof would go through the deck.
			const auto &over=rail->overhead;const auto *bridge=over.transport<2?pack.Model(fmt::format("bridge-{}/middle",over.type)):nullptr;
			const float beams=bridge?-std::min(0.f,bridge->body.bounds.min.y):.13f; // They hang under the deck.
			const float room=over.height*Coordinate::HEIGHT_SCALE-beams-.005f-p.top-p.lift,height=model->body.bounds.max.y;
			if(height>room && room>FLOOR)p.squeeze=(room-FLOOR)/(height-FLOOR);
		}
		if(model->body.Empty() && !p.ground)continue;
		p.bounds={{float(p.x),p.low,float(p.y)},{float(p.x+p.width),p.top,float(p.y+p.length)}};
		if(!model->body.Empty())for(const auto corner:{model->body.bounds.min,model->body.bounds.max})Include(p.bounds,{corner.x+p.x,Squeeze(corner.y,p.squeeze)+p.top+p.lift,corner.z+p.y});
		Snapshot::ContentHasher hash;hash.Add(reinterpret_cast<uintptr_t>(p.model));hash.Add(reinterpret_cast<uintptr_t>(p.bare));hash.Add(reinterpret_cast<uintptr_t>(p.track));
		hash.Add(p.x);hash.Add(p.y);hash.Add(std::bit_cast<uint32_t>(p.low));hash.Add(std::bit_cast<uint32_t>(p.top));hash.Add(p.ground);hash.Add(std::bit_cast<uint32_t>(p.squeeze));
		p.signature=hash.Value();out.push_back(p);
	}
	return out;
}
std::optional<std::vector<FacilityModel>> CatalogStructures::Prepare(const Snapshot::WorldSnapshot &root,const Content::CatalogPack &pack,const std::function<bool(const Bounds3 &)> &visible) {
	if(!root.chunks || root.schema_version!=Snapshot::SchemaVersion)return {};
	if(this->epoch!=root.world_epoch){this->Clear();this->epoch=root.world_epoch;}
	const auto state=root.presentation?*root.presentation:Snapshot::PresentationState{};
	const auto leave=[&](const Chunk &old,Snapshot::ChunkAddress address){for(const auto &p:old.parts)if(const auto at=this->groups.find(p.key);at!=this->groups.end()){at->second.erase(address);if(at->second.empty())this->groups.erase(at);}};
	for(auto it=this->chunks.begin();it!=this->chunks.end();)if(root.chunks->contains(it->first))++it;else{leave(it->second,it->first);it=this->chunks.erase(it);}
	std::set<RenderObjectKey> live;
	for(const auto &[address,source]:*root.chunks) {
		if(!source.structures || !source.terrain || !source.infrastructure)return {};
		auto &chunk=this->chunks[address];
		if(chunk.structures!=source.structures || chunk.terrain!=source.terrain || chunk.infrastructure!=source.infrastructure) {
			auto parts=this->Read(source,address,pack,root.width,root.height);if(!parts){this->Clear();return {};}
			leave(chunk,address);
			chunk={source.structures,source.terrain,source.infrastructure,std::move(*parts),{}};
			for(const auto &p:chunk.parts) {
				this->groups[p.key].insert(address);
				if(!chunk.bounds)chunk.bounds=p.bounds;
				Include(*chunk.bounds,p.bounds.min);Include(*chunk.bounds,p.bounds.max);
			}
		}
		if(chunk.bounds && visible(*chunk.bounds))for(const auto &p:chunk.parts)if(!live.contains(p.key) && visible(p.bounds))live.insert(p.key);
	}
	std::vector<FacilityModel> out;
	for(const auto key:live) {
		std::vector<const Part *> parts;
		for(const auto &address:this->groups.at(key))for(const auto &p:this->chunks.at(address).parts)if(p.key==key)parts.push_back(&p);
		uint8_t palette=0;for(const auto *p:parts)palette=std::max(palette,p->fixed_palette?p->fixed_palette:CatalogCompanyPalette(state,p->owner));
		Snapshot::ContentHasher hash;hash.Add(key);hash.Add(pack.digest);hash.Add(palette);for(const auto *p:parts)hash.Add(p->signature);
		auto &entry=this->built[key];entry.used=true;
		if(entry.models.empty() || entry.signature!=hash.Value()) {
			entry.signature=hash.Value();entry.models.clear();
			auto body=std::make_shared<Scene::MeshDescriptor>(),slab=std::make_shared<Scene::MeshDescriptor>();
			const Part *anchor=parts.front(),*floor=nullptr;for(const auto *p:parts){if(std::tie(p->y,p->x)<std::tie(anchor->y,anchor->x))anchor=p;if(p->slab && p->ground && (!floor || std::tie(p->y,p->x)<std::tie(floor->y,floor->x)))floor=p;}
			for(const auto *p:parts) {
				float squeeze=p->squeeze;if(p->whole)for(const auto *other:parts)squeeze=std::min(squeeze,other->squeeze); // Both halves of a ship depot are one hall.
				const auto at=[&](Vec3 v){return Vec3{v.x+p->x,Squeeze(v.y,squeeze)+p->top+p->lift,v.z+p->y};};
				Append(*body,p->model->body,at);
				if(p->track && !p->track->body.Empty()) {
					// Rails of the real type, no longer than the ones drawn into the building.
					const auto &span=p->model->track.bounds;const bool along=span.max.x-span.min.x>=span.max.z-span.min.z;
					const float from=along?span.min.x:span.min.z,length=(along?span.max.x:span.max.z)-from;
					Append(*body,p->track->body,[&](Vec3 v){(along?v.x:v.z)=from+(along?v.x:v.z)*length;return at(v);});
				}
				if(!p->ground)continue;
				const auto &ground=(p->bare?p->bare:p->model)->ground;auto &mesh=p->slab?*slab:*body;
				Append(mesh,ground,[&](Vec3 v){return Vec3{v.x+p->x,p->top,v.z+p->y};});
				if(!p->slab)continue;
				// The colours of the edge run down the sides of the slab.
				const auto side=[&](float x0,float z0,float x1,float z1) {
					const auto corner=[&](float x,float z)->const Content::CatalogVertex * {for(const auto index:ground.indices){const auto &v=ground.vertices[index];if(v.position.x==x && v.position.z==z)return &v;}return nullptr;};
					const auto *a=corner(x0,z0),*b=corner(x1,z1);if(!a || !b)return;
					const auto place=[&](float x,float z,float y){return Vec3{x+p->x,y,z+p->y};};
					const auto i0=Vertex(mesh,place(x0,z0,p->low),a->uv),i1=Vertex(mesh,place(x1,z1,p->low),b->uv),i2=Vertex(mesh,place(x1,z1,p->top),b->uv),i3=Vertex(mesh,place(x0,z0,p->top),a->uv);
					for(const auto index:{i0,i1,i2,i0,i2,i3})mesh.indices.push_back(index);
				};
				for(unsigned i=0;i<p->width;++i){side(i,p->length,i+1,p->length);side(i+1,0,i,0);}
				for(unsigned i=0;i<p->length;++i){side(p->width,i+1,p->width,i);side(0,i,0,i+1);}
			}
			const auto add=[&](RenderObjectKey id,const Part &p,std::shared_ptr<const Scene::MeshDescriptor> mesh,bool under) {
				FacilityModel model;model.key=id;model.x=p.x;model.y=p.y;model.catalog=std::move(mesh);model.palette=palette;
				Snapshot::ContentHasher own;own.Add(entry.signature);own.Add(under);model.signature=own.Value();
				if(under && key.category!=RenderObjectCategory::House)model.inspection_key=key;
				model.terrain=under && key.category==RenderObjectCategory::House;
				entry.models.push_back(std::move(model));
			};
			if(!body->indices.empty())add(key,*anchor,std::move(body),false);
			if(floor)add(floor->tile,*floor,std::move(slab),true);
		}
		out.insert(out.end(),entry.models.begin(),entry.models.end());
	}
	for(auto it=this->built.begin();it!=this->built.end();)if(it->second.used){it->second.used=false;++it;}else it=this->built.erase(it);
	return out;
}
}
