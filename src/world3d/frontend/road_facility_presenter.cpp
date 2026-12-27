/* OpenTTD-3D, GNU GPL version 2. */
#include "road_facility_presenter.h"
#include "../coordinate.h"
#include "../snapshot/content_hash.h"
#include "../../3rdparty/nlohmann/json.hpp"
namespace World3D::Frontend {
bool IsVoxelRoadFacility(const Snapshot::StructureRecord &s) {return s.kind==Snapshot::StructureClass::RoadDepot || (s.kind==Snapshot::StructureClass::Station && (s.type_id==2 || s.type_id==3 || s.type_id==8));}
Backend::Result<RoadFacilityAppearance> ReadRoadFacilityAppearance(std::string_view bytes) {
	try {
		const auto require=[](bool valid){if(!valid)throw std::invalid_argument("invalid base road facility appearance");};
		require(bytes.size()<=65536);const auto j=nlohmann::json::parse(bytes);require(j.is_object() && j.size()==3 && j.at("schema_version")==1 && j.at("kind")=="voxel-base-road-facilities");
		const auto &colours=j.at("colours");require(colours.is_array() && colours.size()==8);RoadFacilityAppearance out;
		for(unsigned i=0;i<8;++i){require(colours[i].is_array() && colours[i].size()==4);for(const auto &c:colours[i])require(c.is_number_integer() && c>=0 && c<=255);require(colours[i][3]==255);out.colours[i]=colours[i].get<std::array<uint8_t,4>>();}return out;
	}catch(const std::exception &e){return Backend::Error(Backend::ErrorCategory::InvalidData,e.what());}
}
std::optional<std::vector<FacilityModel>> BuildVoxelRoadFacilities(const Snapshot::WorldSnapshot &root,const RoadFacilityAppearance &art,const GeometryView &view) {
	if(root.schema_version!=Snapshot::SchemaVersion || !root.world_epoch || !root.revision || !root.width || !root.height || !root.chunks)return {};
	std::array<std::array<float,4>,8> colours;for(unsigned i=0;i<8;++i)for(unsigned c=0;c<4;++c){const float v=art.colours[i][c]/255.f;colours[i][c]=c==3?v:v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f);}
	std::map<RenderObjectKey,FacilityModel> models;std::map<RenderObjectKey,Snapshot::ContentHasher> hashes;
	for(const auto &[address,chunk]:*root.chunks) {
		if(!chunk.structures || !chunk.terrain || !chunk.infrastructure)return {};
		for(const auto &s:*chunk.structures) {
			if(s.x/16!=address.x || s.y/16!=address.y || !IsVoxelRoadFacility(s))continue;
			const bool depot=s.kind==Snapshot::StructureClass::RoadDepot,waypoint=!depot && s.type_id==8;
			if(!s.key.IsValid() || s.key.category!=(depot?RenderObjectCategory::Tile:RenderObjectCategory::Station) || s.x>=root.width || s.y>=root.height || s.footprint_x!=1 || s.footprint_y!=1 || s.orientation>=(depot?4:6) || (waypoint && s.orientation<4))return {};
			const auto tile=std::ranges::find_if(*chunk.terrain,[&](const auto &t){return t.x==s.x && t.y==s.y;}),end=chunk.terrain->end();
			const auto support=std::ranges::find_if(*chunk.infrastructure,[&](const auto &r){return r.x==s.x && r.y==s.y;});
			constexpr uint8_t bits[]{8,4,2,1,10,5};
			if(tile==end || support==chunk.infrastructure->end())return {};
			const bool road=support->road_type!=63,tram=support->tram_type!=63,through=!depot && s.orientation>=4;
			if((!road && !tram) || (depot && road && tram) || (road && support->road_type!=0) || (tram && (support->tram_type!=1 || (!through && !depot))) || support->road_connections!=(road?bits[s.orientation]:0) || support->tram_connections!=(tram?bits[s.orientation]:0))return {};
			float ground=0;for(unsigned corner=0;corner<4;++corner)ground=std::max(ground,WorldTransform::TileCorner(s.x,s.y,support->has_foundation?support->surface_base_height:tile->base_height,support->has_foundation?support->surface_slope:tile->slope,corner).y);
			auto [at,added]=models.try_emplace(s.key,FacilityModel{s.key,s.x,s.y,{},{}});auto &model=at->second;auto &mesh=model.mesh;if(!added){model.x=std::min(model.x,s.x);model.y=std::min(model.y,s.y);}
			const auto quality=root.presentation?root.presentation->voxel_detail:3;const auto lod=view.Lod(s.x,s.y);const unsigned budget=GeometryBudget(200,quality,lod);
			auto &hash=hashes[s.key];hash.Add(quality);hash.Add(lod);std::apply([&](const auto &...field){(hash.Add(field),...);},Snapshot::ContentFields(s));hash.Add(tile->base_height);hash.Add(tile->slope);hash.Add(support->has_foundation);hash.Add(support->surface_base_height);hash.Add(support->surface_slope);hash.Add(support->road_type);hash.Add(support->tram_type);hash.Add(support->road_connections);hash.Add(support->tram_connections);
			const unsigned rotation=through?s.orientation-4:s.orientation;
			const auto point=[&](Vec3 p){p.x/=32;p.y=ground+p.y/32;p.z/=32;const float x=p.x,z=p.z;if(rotation==1){p.x=z;p.z=1-x;}else if(rotation==2){p.x=1-x;p.z=1-z;}else if(rotation==3){p.x=1-z;p.z=x;}p.x+=s.x;p.z+=s.y;return p;};
			const auto box=[&](float x0,float y0,float z0,float x1,float y1,float z1,unsigned colour){
				const std::array<Vec3,8> corners{{point({x0,y0,z0}),point({x0,y0,z1}),point({x1,y0,z1}),point({x1,y0,z0}),point({x0,y1,z0}),point({x0,y1,z1}),point({x1,y1,z1}),point({x1,y1,z0})}};
				for(const auto face:{std::array<unsigned,4>{4,5,6,7},{3,2,1,0},{0,1,5,4},{1,2,6,5},{2,3,7,6},{3,0,4,7}}) {
					const auto a=corners[face[0]],b=corners[face[1]],c=corners[face[2]];const Vec3 u{b.x-a.x,b.y-a.y,b.z-a.z},v{c.x-a.x,c.y-a.y,c.z-a.z};Vec3 n{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};const float length=std::hypot(n.x,n.y,n.z);n={n.x/length,n.y/length,n.z/length};
					for(const auto triangle:{std::array<unsigned,3>{0,1,2},{0,2,3}})for(auto index:triangle){const auto p=corners[face[index]];if(mesh.positions.empty())mesh.bounds={p,p};else{mesh.bounds.min={std::min(mesh.bounds.min.x,p.x),std::min(mesh.bounds.min.y,p.y),std::min(mesh.bounds.min.z,p.z)};mesh.bounds.max={std::max(mesh.bounds.max.x,p.x),std::max(mesh.bounds.max.y,p.y),std::max(mesh.bounds.max.z,p.z)};}mesh.indices.push_back(uint32_t(mesh.positions.size()));mesh.positions.push_back(p);mesh.normals.push_back(n);mesh.uv0.push_back({0,0});mesh.colours.push_back(colours[colour]);mesh.company_mask.push_back(0);}
				}
			};
			// Flat panels: a roof slope or a canopy costs two triangles where a box costs twelve.
			const auto panel=[&](unsigned corners,const std::array<std::array<float,3>,4> &local,unsigned colour){
				std::array<Vec3,4> p{};for(unsigned i=0;i<corners;++i)p[i]=point({local[i][0],local[i][1],local[i][2]});
				const Vec3 u{p[1].x-p[0].x,p[1].y-p[0].y,p[1].z-p[0].z},v{p[2].x-p[0].x,p[2].y-p[0].y,p[2].z-p[0].z};
				Vec3 n{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};const float length=std::hypot(n.x,n.y,n.z);
				if(!std::isfinite(length) || length==0)return;
				n={n.x/length,n.y/length,n.z/length};
				for(unsigned i=2;i<corners;++i)for(const unsigned index:{0u,i-1,i}){const auto q=p[index];
					if(mesh.positions.empty())mesh.bounds={q,q};else{mesh.bounds.min={std::min(mesh.bounds.min.x,q.x),std::min(mesh.bounds.min.y,q.y),std::min(mesh.bounds.min.z,q.z)};mesh.bounds.max={std::max(mesh.bounds.max.x,q.x),std::max(mesh.bounds.max.y,q.y),std::max(mesh.bounds.max.z,q.z)};}
					mesh.indices.push_back(uint32_t(mesh.positions.size()));mesh.positions.push_back(q);mesh.normals.push_back(n);mesh.uv0.push_back({0,0});mesh.colours.push_back(colours[colour]);mesh.company_mask.push_back(0);
				}
			};
			box(0,0,0,32,2,32,0);box(0,2,0,32,4,6,1);box(0,2,26,32,4,32,1);
			if(depot) {
				box(3,2,4,30,17,6,2);box(3,2,26,30,17,28,2);box(28,2,6,30,17,26,2);box(3,2,6,5,17,9,2);box(3,2,23,5,17,26,2);box(3,14,9,5,17,23,2);
				// W43-011 fixes the road depot under a three-level bridge deck, so the ridge stops at level 20.
				const float eaves=17,ridge=budget>=150?20.f:19.f,m=16,a0=1.5f,a1=31.5f,b0=2.5f,b1=29.5f;
				panel(4,{{{a1,eaves,b0},{a0,eaves,b0},{a0,ridge,m},{a1,ridge,m}}},3);
				panel(4,{{{a0,eaves,b1},{a1,eaves,b1},{a1,ridge,m},{a0,ridge,m}}},3);
				panel(3,{{{3,eaves,4},{3,eaves,28},{3,ridge,m}}},2);
				panel(3,{{{30,eaves,28},{30,eaves,4},{30,ridge,m}}},2);
				panel(4,{{{a1,eaves-.75f,b0},{a0,eaves-.75f,b0},{a0,eaves,b0},{a1,eaves,b0}}},3);
				panel(4,{{{a0,eaves-.75f,b1},{a1,eaves-.75f,b1},{a1,eaves,b1},{a0,eaves,b1}}},3);
				if(tram){box(0,2,11,28,3,12,7);box(0,2,20,28,3,21,7);}
			} else if(waypoint) {
				for(float z:{2.f,28.f}) {
					const unsigned posts=budget>=150?2:1;for(unsigned i=0;i<posts;++i){const float x=4+i*12;box(x,4,z,x+1,8,z+1,7);}
					box(26,4,z-1,28,9,z+1,0);box(26,5,z-1,27,8,z+1,6);
				}
				if(tram){box(0,2,11,32,3,12,7);box(0,2,20,32,3,21,7);}
			} else if(through) {
				// The canopy falls away from the road edge; level 9 is the whole headroom a stop may use.
				for(float z:{0.f,26.f}){box(4,4,z+2,6,8,z+4,2);box(26,4,z+2,28,8,z+4,2);
					const float near=z?z+6:z,far=z?z:z+6;const unsigned shade=s.type_id==3?5:6;
					panel(4,{{{4,9,near},{28,9,near},{28,8.25f,far},{4,8.25f,far}}},shade);
					panel(4,{{{4,8.25f,near},{4,9,near},{28,9,near},{28,8.25f,near}}},shade);}
				if(tram){box(0,2,11,32,3,12,7);box(0,2,20,32,3,21,7);}
			} else {box(28,2,6,30,9,26,2);box(30,6,11,31,8,21,4);box(18,4,2,20,8,4,2);box(26,4,2,28,8,4,2);
				const unsigned shade=s.type_id==3?5:6;
				panel(4,{{{16,8.25f,0},{28,9,0},{28,9,8},{16,8.25f,8}}},shade);
				panel(4,{{{16,8.25f,0},{16,8.25f,8},{28,9,8},{28,9,0}}},shade);}
		}
	}
	std::vector<FacilityModel> out;for(auto &[key,model]:models){if(!Scene::ValidateMeshDescriptor(model.mesh))return {};model.signature=hashes.at(key).Value();out.push_back(std::move(model));}return out;
}
}
