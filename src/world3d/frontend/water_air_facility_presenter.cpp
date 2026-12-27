/* OpenTTD-3D, GNU GPL version 2. */
#include "water_air_facility_presenter.h"
#include "../coordinate.h"
#include "../snapshot/content_hash.h"
#include "../../3rdparty/nlohmann/json.hpp"
namespace World3D::Frontend {
namespace {
bool AirportSurface(uint8_t gfx) {
	return gfx<=18 || gfx==29 || gfx==30 || (gfx>=36 && gfx<=38) || (gfx>=40 && gfx<=42) || gfx==45 || gfx==46 || (gfx>=48 && gfx<=50) || (gfx>=56 && gfx<=60) || gfx==62 || gfx==65 || (gfx>=70 && gfx<=72);
}
bool AirportTerminal(uint8_t gfx) {return gfx==19 || gfx==21 || gfx==22 || gfx==23 || gfx==33 || gfx==34 || gfx==35;}
bool AirportTower(uint8_t gfx) {return gfx==20 || gfx==47 || gfx==63 || gfx==64 || gfx==69;}
bool AirportEquipment(uint8_t gfx) {return gfx==31 || gfx==32 || gfx==39 || gfx==51 || gfx==52 || gfx==73;}
bool AirportPad(uint8_t gfx) {return gfx==53 || gfx==54 || gfx==55 || gfx==61 || gfx==66 || gfx==67 || gfx==68;}
}
bool IsVoxelWaterAirFacility(const Snapshot::StructureRecord &s) {return s.kind==Snapshot::StructureClass::ShipDepot || s.kind==Snapshot::StructureClass::Lock || (s.kind==Snapshot::StructureClass::Station && s.type_id>=4 && s.type_id<=6) || (s.kind==Snapshot::StructureClass::Airport && s.type_id==1 && s.orientation<74);}
Backend::Result<WaterAirFacilityAppearance> ReadWaterAirFacilityAppearance(std::string_view bytes) {
	try {
		const auto require=[](bool valid){if(!valid)throw std::invalid_argument("invalid base water/air facility appearance");};
		require(bytes.size()<=65536);const auto j=nlohmann::json::parse(bytes);require(j.is_object() && j.size()==3 && j.at("schema_version")==1 && j.at("kind")=="voxel-base-water-air-facilities");
		const auto &colours=j.at("colours");require(colours.is_array() && colours.size()==10);WaterAirFacilityAppearance out;
		for(unsigned i=0;i<10;++i){require(colours[i].is_array() && colours[i].size()==4);for(const auto &c:colours[i])require(c.is_number_integer() && c>=0 && c<=255);require(colours[i][3]==255);out.colours[i]=colours[i].get<std::array<uint8_t,4>>();}return out;
	}catch(const std::exception &e){return Backend::Error(Backend::ErrorCategory::InvalidData,e.what());}
}
std::optional<std::vector<FacilityModel>> BuildVoxelWaterAirFacilities(const Snapshot::WorldSnapshot &root,const WaterAirFacilityAppearance &art,const GeometryView &view) {
	if(root.schema_version!=Snapshot::SchemaVersion || !root.world_epoch || !root.revision || !root.width || !root.height || !root.chunks)return {};
	std::array<std::array<float,4>,10> colours;for(unsigned i=0;i<10;++i)for(unsigned c=0;c<4;++c){const float v=art.colours[i][c]/255.f;colours[i][c]=c==3?v:v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f);}
	std::map<RenderObjectKey,FacilityModel> models;std::map<RenderObjectKey,Snapshot::ContentHasher> hashes;
	for(const auto &[address,chunk]:*root.chunks) {
		if(!chunk.structures || !chunk.terrain || !chunk.infrastructure)return {};
		for(const auto &s:*chunk.structures) {
			if(s.x/16!=address.x || s.y/16!=address.y || !IsVoxelWaterAirFacility(s))continue;
			const bool lock=s.kind==Snapshot::StructureClass::Lock,airport=s.kind==Snapshot::StructureClass::Airport,station=s.kind==Snapshot::StructureClass::Station || airport,dock=station && s.type_id==5,buoy=station && s.type_id==6,oilrig=station && s.type_id==4;
			if(!s.key.IsValid() || s.key.category!=(station?RenderObjectCategory::Station:RenderObjectCategory::Tile) || s.x>=root.width || s.y>=root.height || (oilrig && uint64_t(s.x)+2>root.width) || s.footprint_x!=1 || s.footprint_y!=1 || s.orientation>=(dock?6:(buoy || oilrig)?1:airport?74:4) || (!station && s.type_id>=(lock?3u:2u)))return {};
			const auto tile=std::ranges::find_if(*chunk.terrain,[&](const auto &t){return t.x==s.x && t.y==s.y;});if(tile==chunk.terrain->end() || tile->tile_class!=(station?Snapshot::TileClass::Station:Snapshot::TileClass::Water))return {};
			float ground=tile->base_height*World3D::Coordinate::HEIGHT_SCALE;
			const auto support=std::ranges::find_if(*chunk.infrastructure,[&](const auto &f){return f.x==s.x && f.y==s.y;});
			if(airport) {if(support==chunk.infrastructure->end() || (support->has_foundation?support->surface_slope:tile->slope)!=0)return {};if(support->has_foundation)ground=support->surface_base_height*World3D::Coordinate::HEIGHT_SCALE;}
			else {constexpr uint8_t uphill[]{12,6,3,9},shore[]{3,9,12,6};if(tile->slope!=(lock && s.type_id==0?uphill[s.orientation]:dock && s.orientation<4?shore[s.orientation]:0))return {};}
			const auto origin=WorldTransform::TileCorner(s.x,s.y,tile->base_height,tile->slope,3);const float dx=WorldTransform::TileCorner(s.x,s.y,tile->base_height,tile->slope,0).y-origin.y,dz=WorldTransform::TileCorner(s.x,s.y,tile->base_height,tile->slope,2).y-origin.y;
			auto [at,added]=models.try_emplace(s.key,FacilityModel{s.key,s.x,s.y,{},{}});auto &model=at->second;auto &mesh=model.mesh;if(!added){model.x=std::min(model.x,s.x);model.y=std::min(model.y,s.y);}
			const auto quality=root.presentation?root.presentation->voxel_detail:3;const auto lod=view.Lod(s.x,s.y);const unsigned budget=GeometryBudget(200,quality,lod);
			auto &hash=hashes[s.key];hash.Add(quality);hash.Add(lod);std::apply([&](const auto &...field){(hash.Add(field),...);},Snapshot::ContentFields(s));hash.Add(tile->base_height);hash.Add(tile->slope);
			if(airport){hash.Add(support->has_foundation);hash.Add(support->surface_base_height);hash.Add(support->surface_slope);}
			const unsigned rotation=airport || oilrig?0:lock?s.orientation&1:dock && s.orientation>=4?s.orientation-4:s.orientation;
			const auto point=[&](Vec3 p){p.x/=32;p.z/=32;const float x=p.x,z=p.z;if(rotation==1){p.x=z;p.z=1-x;}else if(rotation==2){p.x=1-x;p.z=1-z;}else if(rotation==3){p.x=1-z;p.z=x;}p.y=(lock?origin.y+dx*p.x+dz*p.z:ground)+p.y/32;p.x+=s.x;p.z+=s.y;return p;};
			// Flat panels: a roof slope or a gable costs two triangles where a box costs twelve.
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
			const auto box=[&](float x0,float y0,float z0,float x1,float y1,float z1,unsigned colour){
				const std::array<Vec3,8> corners{{point({x0,y0,z0}),point({x0,y0,z1}),point({x1,y0,z1}),point({x1,y0,z0}),point({x0,y1,z0}),point({x0,y1,z1}),point({x1,y1,z1}),point({x1,y1,z0})}};
				for(const auto face:{std::array<unsigned,4>{4,5,6,7},{3,2,1,0},{0,1,5,4},{1,2,6,5},{2,3,7,6},{3,0,4,7}}) {
					const auto a=corners[face[0]],b=corners[face[1]],c=corners[face[2]];const Vec3 u{b.x-a.x,b.y-a.y,b.z-a.z},v{c.x-a.x,c.y-a.y,c.z-a.z};Vec3 n{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};const float length=std::hypot(n.x,n.y,n.z);n={n.x/length,n.y/length,n.z/length};
					for(const auto triangle:{std::array<unsigned,3>{0,1,2},{0,2,3}})for(auto index:triangle){const auto p=corners[face[index]];if(mesh.positions.empty())mesh.bounds={p,p};else{mesh.bounds.min={std::min(mesh.bounds.min.x,p.x),std::min(mesh.bounds.min.y,p.y),std::min(mesh.bounds.min.z,p.z)};mesh.bounds.max={std::max(mesh.bounds.max.x,p.x),std::max(mesh.bounds.max.y,p.y),std::max(mesh.bounds.max.z,p.z)};}mesh.indices.push_back(uint32_t(mesh.positions.size()));mesh.positions.push_back(p);mesh.normals.push_back(n);mesh.uv0.push_back({0,0});mesh.colours.push_back(colours[colour]);mesh.company_mask.push_back(0);}
				}
			};
			if(lock) {box(0,0,0,32,6,2,1);box(0,0,30,32,s.type_id==2?6:10,32,1);}
			else if(dock) {const float top=32*Coordinate::HEIGHT_SCALE;box(0,top-2,8,32,top,24,0);for(float x:{2.f,28.f})for(float z:{9.f,21.f})box(x,0,z,x+2,top-2,z+2,1);for(float x:{4.f,24.f})box(x,top-1,9,x+2,top,11,2);}
			else if(buoy) {box(10,0,10,22,2,22,7);box(12,2,12,20,3,20,6);box(15,3,15,17,4,17,7);box(14,4,14,18,5,18,6);}
			else if(oilrig) {
				for(float x:{34.f,58.f})for(float z:{2.f,26.f})box(x,0,z,x+4,52,z+4,3);box(32,52,0,64,53,32,8);
				box(41,53,7,44,54,25,6);box(52,53,7,55,54,25,6);box(44,53,14,52,54,17,6);
				// Complete the original level deck around the three H strokes without overlapping top faces.
				box(32,53,0,41,54,32,8);box(55,53,0,64,54,32,8);box(41,53,0,55,54,7,8);box(41,53,25,55,54,32,8);box(44,53,7,52,54,14,8);box(44,53,17,52,54,25,8);
			}
			else if(airport && s.orientation==44) {
				box(2,0,2,30,54,30,3);for(float y:{22.f}){box(1,y,3,2,y+6,29,4);box(30,y,3,31,y+6,29,4);box(3,y,1,29,y+6,2,4);box(3,y,30,29,y+6,31,4);}
				box(0,54,0,32,59,32,8);box(9,59,7,12,60,25,6);box(20,59,7,23,60,25,6);box(12,59,14,20,60,17,6);
			}
			else if(airport && AirportTerminal(s.orientation)) {
				const auto gfx=s.orientation;const bool small=gfx>=33;box(0,0,0,32,.5f,32,small?9:3);
				std::array<float,5> shape{};switch(gfx){case 19:shape={4,0,26,32,40};break;case 21:shape={0,2,28,30,30};break;case 22:shape={6,6,26,28,35};break;case 23:shape={0,6,32,28,40};break;case 33:shape={8,8,24,24,16};break;case 34:shape={6,10,26,26,12};break;case 35:shape={0,0,30,30,30};break;}
				const auto [x0,z0,x1,z1,h]=shape;box(x0+1,0,z0+1,x1-1,h-4,z1-1,small?0:3);
				box(x0,h-4,z0,x1,h-3,z1,small?2:3);box(x0+3,h-3,z0+3,x1-3,h,z1-3,small?2:3);
				if(budget>=100)for(float y=4;y+4<=h-4;y+=std::max(10.f,h)){box(x0,y,z0+2,x0+1,y+4,z1-2,4);box(x1-1,y,z0+2,x1,y+4,z1-2,4);box(x0+2,y,z0,x1-2,y+4,z0+1,4);box(x0+2,y,z1-1,x1-2,y+4,z1,4);}
			}
			else if(airport && AirportTower(s.orientation)) {
				const auto gfx=s.orientation;box(0,0,0,32,.5f,32,gfx==20?9:3);
				if(gfx==20 || gfx==47){box(12,0,12,20,48,20,3);box(8,48,8,24,58,24,3);box(6,58,6,26,60,26,3);box(7,50,9,8,56,23,4);box(24,50,9,25,56,23,4);box(9,50,7,23,56,8,4);box(9,50,24,23,56,25,4);}
				else {box(6,0,6,26,12,26,3);box(5,12,5,27,13,27,3);
					// W43-003 fixes the low office envelope at level 16, so the ridge sits exactly on it.
					panel(4,{{{28,13,4},{4,13,4},{4,16,16},{28,16,16}}},3);panel(4,{{{4,13,28},{28,13,28},{28,16,16},{4,16,16}}},3);
					panel(3,{{{6,13,6},{6,13,26},{6,16,16}}},3);panel(3,{{{26,13,26},{26,13,6},{26,16,16}}},3);
					box(5,4,8,6,10,24,4);box(26,4,8,27,10,24,4);box(8,4,5,24,10,6,4);box(8,4,26,24,10,27,4);}
			}
			else if(airport && AirportEquipment(s.orientation)) {
				const auto gfx=s.orientation;box(0,0,0,32,.5f,32,gfx==51 || gfx==52?3:9);
				if(gfx==32){for(float x:{10.f,20.f})for(float z:{10.f,20.f})box(x,0,z,x+1,68,z+1,3);for(float y=8;y<68;y+=budget>=150?32:64){box(10,y,10,21,y+1,11,3);box(10,y,20,21,y+1,21,3);}box(15,0,15,17,70,17,3);box(14,68,14,18,70,18,7);}
				else if(gfx==39 || gfx==73){box(8,0,22,10,20,24,3);box(10,16,22,22,20,26,7);box(13,16,21,15,20,27,6);box(18,17,21,20,19,27,6);}
				else {box(14,0,14,18,6,18,3);box(6,6,14,26,8,18,3);box(14,7,10,18,8,22,3);}
			}
			else if(airport && AirportPad(s.orientation)) {
				box(0,0,0,32,.5f,32,3);box(3,.5f,3,29,.75f,29,8);box(9,.75f,7,12,1,25,6);box(20,.75f,7,23,1,25,6);box(12,.75f,14,20,1,17,6);
			}
			else if(airport && s.orientation>=25 && s.orientation<=28) {
				const auto gfx=s.orientation;box(0,0,0,32,.5f,32,3);
				if(gfx<=26){box(6,.5f,15,26,1,17,6);box(15,.5f,6,17,1,26,6);}
				if(gfx==28){box(0,0,16,28,14,22,3);box(2,5,15,26,11,16,4);box(2,5,22,26,11,23,4);}
				else {const std::array<float,4> cabin=gfx==25?std::array<float,4>{14,22,20,28}:gfx==26?std::array<float,4>{4,14,10,20}:std::array<float,4>{6,4,12,10};const auto [x0,z0,x1,z1]=cabin;box(x0+2,0,z0+2,x1-2,10,z1-2,3);box(x0,10,z0,x1,14,z1,3);box(x0+1,11,z0-1,x1-1,13,z0,4);box(x0+1,11,z1,x1-1,13,z1+1,4);}
			}
			else if(airport && AirportSurface(s.orientation)) {
				const auto gfx=s.orientation;const bool runway=(gfx>=14 && gfx<=18) || (gfx>=40 && gfx<=42) || gfx==45 || gfx==46 || gfx==49 || gfx==50 || (gfx>=57 && gfx<=60);
				const bool grass=gfx==29 || gfx==30 || (gfx>=36 && gfx<=38) || (gfx>=40 && gfx<=42);
				if(gfx==71 || gfx==72){box(0,0,0,16,.5f,32,gfx==71?9:3);box(16,0,0,32,.5f,32,gfx==71?3:9);}else box(0,0,0,32,.5f,32,grass?9:runway?8:3);
				if(runway) {for(float x:{2.f,16.f})box(x,.5f,15,x+6,1,17,6);box(0,.5f,3,32,1,4,6);box(0,.5f,28,32,1,29,6);}
				else if(gfx==3){box(6,.5f,15,26,1,17,6);box(15,.5f,6,17,1,26,6);}
				else if(gfx>=4 && gfx<=13) {
					if(gfx==4 || gfx==6 || gfx==8 || gfx==10)box(15,.5f,0,17,1,32,6);else box(0,.5f,15,32,1,17,6);
					if(gfx>=6 && gfx<=9){if(gfx%2)box(15,.5f,gfx==7?16:0,17,1,gfx==7?32:16,6);else box(gfx==6?0:16,.5f,15,gfx==6?16:32,1,17,6);}
				}
			}
			else if(airport && (s.orientation==24 || s.orientation==43)) {
				box(0,0,0,32,1,32,8);box(0,1,0,4,26,32,3);box(28,1,0,32,26,32,3);box(4,1,0,28,26,2,3);
				const unsigned roof=s.orientation==43?2:3;box(0,26,0,32,27,32,roof);box(4,27,0,28,28,32,roof);box(1,8,6,2,16,24,4);box(30,8,6,31,16,24,4);
			}
			else if(airport)return {};
			else {
				box(0,0,0,32,17,2,1);box(0,0,30,32,17,32,1);box(0,17,0,32,18,32,2);if(budget>=150)box(4,18,6,28,20,26,2);
				box(0,0,2,2,17,8,0);box(0,0,24,2,17,30,0);box(0,14,8,2,17,24,0);box(8,7,2,26,13,3,4);box(8,7,29,26,13,30,4);
			}
			if(airport) {
				uint8_t fences=0; // NW(z0), NE(x0), SE(z1), SW(x1), per station_land.h.
				switch(s.orientation){case 1:case 25:case 49:case 50:case 54:case 64:case 68:fences=1;break;case 30:case 32:case 39:case 48:case 52:case 73:fences=2;break;case 14:case 15:case 16:case 17:case 18:case 40:case 41:case 42:case 65:fences=4;break;case 2:case 13:case 20:case 31:case 36:case 51:case 53:fences=8;break;case 56:fences=10;break;case 57:case 67:fences=9;break;case 58:case 62:case 66:fences=12;break;case 59:case 63:fences=3;break;case 60:case 61:case 70:fences=6;break;default:break;}
				for(unsigned edge=0;edge<4;++edge)if(fences&(1u<<edge)) {
					const bool along_x=edge%2==0;const float side=edge<2?0:31;
					for(float y:{4.f})if(along_x)box(0,y,side,32,y+2,side+1,3);else box(side,y,0,side+1,y+2,32,3);
					for(float p:{0.f,31.f})if(along_x)box(p,0,side,p+1,6,side+1,3);else box(side,0,p,side+1,6,p+1,3);
				}
			}
		}
	}
	std::vector<FacilityModel> out;for(auto &[key,model]:models){if(!Scene::ValidateMeshDescriptor(model.mesh))return {};model.signature=hashes.at(key).Value();out.push_back(std::move(model));}return out;
}
}
