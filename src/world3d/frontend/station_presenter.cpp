/* OpenTTD-3D, GNU GPL version 2. */
#include "station_presenter.h"
#include "../coordinate.h"
#include "../snapshot/content_hash.h"
#include "../../3rdparty/nlohmann/json.hpp"
namespace World3D::Frontend {
bool IsVoxelRailFacility(const Snapshot::StructureRecord &s) {
	return s.kind==Snapshot::StructureClass::RailDepot || (s.kind==Snapshot::StructureClass::Station && (s.type_id==0 || s.type_id==7));
}
Backend::Result<RailFacilityAppearance> ReadRailFacilityAppearance(std::string_view bytes) {
	try {
		const auto require=[](bool valid){if(!valid)throw std::invalid_argument("invalid base rail facility appearance");};
		require(bytes.size()<=65536);const auto j=nlohmann::json::parse(bytes);
		require(j.is_object() && j.size()==3 && j.at("schema_version")==1 && j.at("kind")=="voxel-base-rail-facilities");
		const auto &colours=j.at("colours");require(colours.is_array() && colours.size()==9);RailFacilityAppearance out;
		for(unsigned i=0;i<9;++i){require(colours[i].is_array() && colours[i].size()==4);for(const auto &c:colours[i])require(c.is_number_integer() && c>=0 && c<=255);require(colours[i][3]==255);out.colours[i]=colours[i].get<std::array<uint8_t,4>>();}
		return out;
	}catch(const std::exception &e){return Backend::Error(Backend::ErrorCategory::InvalidData,e.what());}
}
std::optional<std::vector<RailFacilityModel>> BuildVoxelRailFacilities(const Snapshot::WorldSnapshot &root,const RailFacilityAppearance &art,const GeometryView &view) {
	if(root.schema_version!=Snapshot::SchemaVersion || !root.world_epoch || !root.revision || !root.width || !root.height || !root.chunks)return {};
	std::array<std::array<float,4>,9> colours;
	for(unsigned i=0;i<9;++i)for(unsigned c=0;c<4;++c){const float v=art.colours[i][c]/255.f;colours[i][c]=c==3?v:v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f);}
	std::map<RenderObjectKey,RailFacilityModel> models;std::map<RenderObjectKey,Snapshot::ContentHasher> hashes;
	for(const auto &[address,chunk]:*root.chunks) {
		if(!chunk.structures || !chunk.terrain || !chunk.infrastructure)return {};
		for(const auto &s:*chunk.structures) {
			if(s.x/16!=address.x || s.y/16!=address.y || !IsVoxelRailFacility(s))continue;
			const bool depot=s.kind==Snapshot::StructureClass::RailDepot,waypoint=s.type_id==7 && !depot;
			if(!s.key.IsValid() || s.key.category!=(depot?RenderObjectCategory::Tile:RenderObjectCategory::Station) || s.x>=root.width || s.y>=root.height || s.footprint_x!=1 || s.footprint_y!=1 || s.orientation>=(depot?4:waypoint?2:8))return {};
			const auto tile=std::ranges::find_if(*chunk.terrain,[&](const auto &t){return t.x==s.x && t.y==s.y;});
			const auto support=std::ranges::find_if(*chunk.infrastructure,[&](const auto &r){return r.x==s.x && r.y==s.y;});
			if(tile==chunk.terrain->end() || support==chunk.infrastructure->end() || support->rail_type>3)return {};
			float ground=0;for(unsigned corner=0;corner<4;++corner)ground=std::max(ground,WorldTransform::TileCorner(s.x,s.y,support->has_foundation?support->surface_base_height:tile->base_height,support->has_foundation?support->surface_slope:tile->slope,corner).y);
			auto [at,added]=models.try_emplace(s.key,RailFacilityModel{s.key,s.x,s.y,{},{}});auto &model=at->second;auto &mesh=model.mesh;
			if(!added){model.x=std::min(model.x,s.x);model.y=std::min(model.y,s.y);}
			const auto quality=root.presentation?root.presentation->voxel_detail:3;const auto lod=view.Lod(s.x,s.y);const unsigned budget=GeometryBudget(200,quality,lod);
			auto &hash=hashes[s.key];hash.Add(quality);hash.Add(lod);std::apply([&](const auto &...field){(hash.Add(field),...);},Snapshot::ContentFields(s));hash.Add(tile->base_height);hash.Add(tile->slope);hash.Add(support->has_foundation);hash.Add(support->surface_base_height);hash.Add(support->surface_slope);hash.Add(support->rail_type);
			const unsigned rotation=depot?s.orientation:(s.orientation&1);
			const auto point=[&](Vec3 p){p.x/=32;p.y=ground+p.y/32;p.z/=32;const float x=p.x,z=p.z;
				if(rotation==1){p.x=z;p.z=1-x;}else if(rotation==2){p.x=1-x;p.z=1-z;}else if(rotation==3){p.x=1-z;p.z=x;}p.x+=s.x;p.z+=s.y;return p;
			};
			const auto box=[&](float x0,float y0,float z0,float x1,float y1,float z1,unsigned colour){
				const std::array<Vec3,8> corners{{point({x0,y0,z0}),point({x0,y0,z1}),point({x1,y0,z1}),point({x1,y0,z0}),point({x0,y1,z0}),point({x0,y1,z1}),point({x1,y1,z1}),point({x1,y1,z0})}};
				for(const auto face:{std::array<unsigned,4>{4,5,6,7},{3,2,1,0},{0,1,5,4},{1,2,6,5},{2,3,7,6},{3,0,4,7}}) {
					const auto a=corners[face[0]],b=corners[face[1]],c=corners[face[2]];const Vec3 u{b.x-a.x,b.y-a.y,b.z-a.z},v{c.x-a.x,c.y-a.y,c.z-a.z};Vec3 n{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};const float length=std::hypot(n.x,n.y,n.z);n={n.x/length,n.y/length,n.z/length};
					for(const auto triangle:{std::array<unsigned,3>{0,1,2},{0,2,3}})for(auto index:triangle){const auto p=corners[face[index]];
						if(mesh.positions.empty())mesh.bounds={p,p};else{mesh.bounds.min={std::min(mesh.bounds.min.x,p.x),std::min(mesh.bounds.min.y,p.y),std::min(mesh.bounds.min.z,p.z)};mesh.bounds.max={std::max(mesh.bounds.max.x,p.x),std::max(mesh.bounds.max.y,p.y),std::max(mesh.bounds.max.z,p.z)};}
						mesh.indices.push_back(uint32_t(mesh.positions.size()));mesh.positions.push_back(p);mesh.normals.push_back(n);mesh.uv0.push_back({0,0});mesh.colours.push_back(colours[colour]);mesh.company_mask.push_back(0);
					}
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
			box(0,0,0,32,1,32,0);box(0,1,8,32,4,24,4);
			const unsigned sleepers=budget>=200?3:budget>=150?2:budget>=100?1:0;for(unsigned i=0;i<sleepers;++i){const float x=4+i*24.f/std::max(1u,sleepers-1);box(x,4,8,x+1,5,24,4);}
			if(support->rail_type<2){box(0,5,13,32,6,14,5+support->rail_type);box(0,5,18,32,6,19,5+support->rail_type);}
			else if(support->rail_type==2)box(0,4,14,32,8,18,7);
			else {box(0,4,9,32,7,11,8);box(0,4,21,32,7,23,8);box(0,4,11,32,5,21,5);}
			if(depot) {
				box(3,1,4,30,17,6,1);box(3,1,26,30,17,28,1);box(28,1,6,30,17,26,1);
				box(3,1,6,5,17,9,1);box(3,1,23,5,17,26,1);box(3,14,9,5,17,23,1);
				// A real pitched roof with eaves instead of a flat slab; the ridge runs along the depot.
				// W43-007 fixes the depot roof under the lowest bridge deck, so the ridge must stay below level 22.
				const float eaves=17,ridge=budget>=200?21.f:20.f,m=16,a0=1.5f,a1=31.5f,b0=2.5f,b1=29.5f;
				panel(4,{{{a1,eaves,b0},{a0,eaves,b0},{a0,ridge,m},{a1,ridge,m}}},2);
				panel(4,{{{a0,eaves,b1},{a1,eaves,b1},{a1,ridge,m},{a0,ridge,m}}},2);
				panel(3,{{{3,eaves,4},{3,eaves,28},{3,ridge,m}}},1);
				panel(3,{{{30,eaves,28},{30,eaves,4},{30,ridge,m}}},1);
				panel(4,{{{a1,eaves-1,b0},{a0,eaves-1,b0},{a0,eaves,b0},{a1,eaves,b0}}},2);
				panel(4,{{{a0,eaves-1,b1},{a1,eaves-1,b1},{a1,eaves,b1},{a0,eaves,b1}}},2);
			} else {
				// Native corner supports may pass the bare/small platforms.
				box(0,1,0,32,6,10,0);box(0,1,22,32,6,32,0);
				// Shelters and the platform building carry a single-pitch canopy that oversails the platform edge.
				// A single-pitch canopy that oversails the platform edge, kept inside the native tile.
				if(waypoint){for(float z:{0.f,22.f}){const float near=z?20.5f:0,far=z?32.f:11.5f,high=z?8.5f:10,low=z?10.f:8.5f;
					box(4,6,z,8,8,z+10,1);
					panel(4,{{{3,high,near},{9,high,near},{9,low,far},{3,low,far}}},2);
					panel(4,{{{3,high-.6f,near},{3,high,near},{9,high,near},{9,high-.6f,near}}},2);}}
				else if((s.orientation/2)==1){box(4,6,0,28,8,9,1);
					panel(4,{{{3,11,0},{29,11,0},{29,9,11.5f},{3,9,11.5f}}},2);
					panel(4,{{{3,10.4f,0},{3,11,0},{29,11,0},{29,10.4f,0}}},2);
					box(5,6,9,27,7,10,3);}
				else if(s.orientation>=4){const float z=s.orientation<6?2:28;box(2,6,z,4,32,z+2,1);box(28,6,z,30,32,z+2,1);box(0,32,0,32,34,32,2);if(budget>=150)box(4,34,8,28,36,24,3);}
			}
		}
	}
	std::vector<RailFacilityModel> out;for(auto &[key,model]:models){if(!Scene::ValidateMeshDescriptor(model.mesh))return {};model.signature=hashes.at(key).Value();out.push_back(std::move(model));}return out;
}
}
