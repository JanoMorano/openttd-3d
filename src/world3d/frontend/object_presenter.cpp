/* OpenTTD-3D, GNU GPL version 2. */
#include "object_presenter.h"
#include "../../3rdparty/nlohmann/json.hpp"
#include "../coordinate.h"
#include "../snapshot/content_hash.h"
#include "../landscape/terrain_mesher.h"
#include "../picking/ray_geometry.h"
#include "../math/object_frustum.h"
#include <bit>
namespace World3D::Frontend {
bool IsVoxelObject(const Snapshot::StructureRecord &s){return s.kind==Snapshot::StructureClass::Object;}
Backend::Result<ObjectAppearance> ReadObjectAppearance(std::string_view bytes){
	try{
		const auto need=[](bool okay){if(!okay)throw std::invalid_argument("invalid base object appearance");};
		need(bytes.size()<=65536);const auto j=nlohmann::json::parse(bytes);need(j.is_object() && (j.size()==5 || (j.size()==6 && j.contains("surface_bindings"))) && j.at("schema_version")==1 && j.at("kind")=="voxel-base-objects");ObjectAppearance art;
		const auto integer=[&](const auto &v,unsigned max){need(v.is_number_integer() && v>=0 && v<=max);return v.template get<unsigned>();};
		const auto &colours=j.at("colours");need(colours.is_array() && colours.size()==32);for(unsigned i=0;i<32;++i){need(colours[i].is_array() && colours[i].size()==4);for(unsigned c=0;c<4;++c)art.colours[i][c]=integer(colours[i][c],255);need(art.colours[i][3]==255);}
		const auto draw=[&](const auto &r){need(r.is_array() && r.size()==4 && r[2].is_boolean() && r[3].is_boolean());ObjectDraw d{uint16_t(integer(r[0],65535)),uint16_t(integer(r[1],65535)),r[2].template get<bool>(),r[3].template get<bool>()};need(d.ground && (d.upper || !d.upper_recolour));return d;};
		const auto &objects=j.at("objects"),&hq=j.at("headquarters");need(objects.is_array() && objects.size()==4 && hq.is_array() && hq.size()==5);for(unsigned i=0;i<4;++i){art.objects[i]=draw(objects[i]);need(art.objects[i].upper);}
		for(unsigned size=0;size<5;++size){need(hq[size].is_array() && hq[size].size()==4);for(unsigned part=0;part<4;++part){art.headquarters[size][part]=draw(hq[size][part]);need(bool(art.headquarters[size][part].upper)==(size>=2 && part<3));}}
		if(j.contains("surface_bindings")){
			const auto &bindings=j.at("surface_bindings");need(bindings.is_array());
			for(const auto &binding:bindings){
				need(binding.is_object() && binding.size()==3);const auto sprite=uint16_t(integer(binding.at("sprite"),65535));const auto slot=uint8_t(integer(binding.at("slot"),32));
				need(std::ranges::any_of(art.objects,[&](const auto &object){return object.upper==sprite && !object.upper_recolour;}));
				const auto &faces=binding.at("faces");need(faces.is_array() && faces.size()==6);std::array<std::string,6> patches;
				for(unsigned face=0;face<6;++face){need(faces[face].is_string());patches[face]=faces[face].get<std::string>();need(!patches[face].empty() && patches[face].size()<=96 && std::ranges::all_of(patches[face],[](char c){return (c>='a' && c<='z') || (c>='0' && c<='9') || c=='-';}));}
				need(art.surfaces[sprite].emplace(slot,std::move(patches)).second);
			}
		}
		return art;
	}catch(const std::exception &e){return Backend::Error(Backend::ErrorCategory::InvalidData,e.what());}
}
std::optional<std::vector<FacilityModel>> BuildVoxelObjects(const Snapshot::WorldSnapshot &root,const ObjectAppearance &art,const ObjectPalette &palette,const GeometryView &view){
	if(root.schema_version!=Snapshot::SchemaVersion || !root.world_epoch || !root.revision || !root.width || !root.height || !root.chunks || !root.presentation || root.presentation->climate>3)return {};
	const auto frustum=ObjectFrustum::Build(view.object_view_projection,view.admission_margin);if(!frustum)return {};
	for(const auto &c:palette)for(float v:c)if(!std::isfinite(v) || v<0 || v>1)return {};
	std::array<std::array<float,4>,32> colours;for(unsigned i=0;i<32;++i)for(unsigned c=0;c<4;++c){const float v=art.colours[i][c]/255.f;colours[i][c]=c==3?v:v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f);}
	for(const auto &[address,c]:*root.chunks)if(!c.terrain || !c.structures)return {};
	const auto terrain=[&](uint32_t x,uint32_t y)->const Snapshot::TerrainRecord *{
		const auto owner=root.chunks->find({x/16,y/16});if(owner==root.chunks->end())return nullptr;
		const auto &tiles=*owner->second.terrain;const auto found=std::ranges::find_if(tiles,[&](const auto &tile){return tile.x==x && tile.y==y;});return found==tiles.end()?nullptr:&*found;
	};
	std::set<RenderObjectKey> seen;std::vector<FacilityModel> models;
	for(const auto &[address,c]:*root.chunks)for(const auto &s:*c.structures){
		if(!IsVoxelObject(s) || s.x/16!=address.x || s.y/16!=address.y)continue;
		const unsigned size=s.type_id==4?2:1;
		if(!s.key.IsValid() || s.key.category!=RenderObjectCategory::Object || s.type_id>=5 || s.orientation || s.footprint_x!=size || s.footprint_y!=size || uint64_t(s.x)+size>root.width || uint64_t(s.y)+size>root.height || (s.type_id==4 && s.animation_frame>4) || !seen.insert(s.key).second)return {};
		const auto quality=root.presentation?root.presentation->voxel_detail:3;const auto lod=view.Lod(s.x,s.y);const unsigned budget=GeometryBudget(s.type_id==0 || s.type_id==4?300:200,quality,lod);
		float ground=0,lowest=INFINITY;Snapshot::ContentHasher hash;hash.Add(quality);hash.Add(lod);std::apply([&](const auto &...v){(hash.Add(v),...);},Snapshot::ContentFields(s));hash.Add(root.presentation->climate);
		for(unsigned y=s.y;y<s.y+size;++y)for(unsigned x=s.x;x<s.x+size;++x){const auto *at=terrain(x,y);if(!at || at->tile_class!=Snapshot::TileClass::Object || !at->key.IsValid())return {};const auto &t=*at;hash.Add(t.base_height);hash.Add(t.slope);for(unsigned corner=0;corner<4;++corner){const auto height=WorldTransform::TileCorner(x,y,t.base_height,t.slope,corner).y;ground=std::max(ground,height);lowest=std::min(lowest,height);}}
		std::array<float,4> owner{1,1,1,1};const auto company=std::ranges::find(root.presentation->companies,s.owner,&Snapshot::CompanyColours::id);if(s.owner!=16 && company==root.presentation->companies.end())return {};if(company!=root.presentation->companies.end()){if(company->colour>=palette.size())return {};owner=palette[company->colour];if(owner[3]!=1)return {};}
		if(s.type_id>=2)for(float v:owner)hash.Add(std::bit_cast<uint32_t>(v));
		constexpr std::array<float,5> heights{78,53,27,11,49};
		const bool admitted=frustum->Intersects({{float(s.x),lowest,float(s.y)},{float(s.x+size),ground+heights[s.type_id]/32,float(s.y+size)}});
		FacilityModel upper{s.key,s.x,s.y,{},hash.Value()};if(s.type_id<4 && !art.objects[s.type_id].upper_recolour)upper.surface_sprite=art.objects[s.type_id].upper;Scene::MeshDescriptor *output=nullptr;std::vector<FacilityMaterialGroup> *groups=nullptr;bool valid=true;
		const auto triangle=[&](Vec3 a,Vec3 b,Vec3 c,std::array<float,4> colour,std::array<float,2> uva={0,0},std::array<float,2> uvb={0,0},std::array<float,2> uvc={0,0}){auto &m=*output;const Vec3 u{b.x-a.x,b.y-a.y,b.z-a.z},v{c.x-a.x,c.y-a.y,c.z-a.z};Vec3 n{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};const float length=std::hypot(n.x,n.y,n.z);if(length==0){valid=false;return;}n={n.x/length,n.y/length,n.z/length};if(!IsFinite(a) || !IsFinite(b) || !IsFinite(c) || !IsFinite(n)){valid=false;return;}if(!admitted)return;const std::array<std::pair<Vec3,std::array<float,2>>,3> corners{{{a,uva},{b,uvb},{c,uvc}}};for(const auto &[p,uv]:corners){if(m.positions.empty())m.bounds={p,p};else{m.bounds.min={std::min(m.bounds.min.x,p.x),std::min(m.bounds.min.y,p.y),std::min(m.bounds.min.z,p.z)};m.bounds.max={std::max(m.bounds.max.x,p.x),std::max(m.bounds.max.y,p.y),std::max(m.bounds.max.z,p.z)};}m.indices.push_back(uint32_t(m.positions.size()));m.positions.push_back(p);m.normals.push_back(n);m.uv0.push_back(uv);m.colours.push_back(colour);m.company_mask.push_back(0);}};
		const auto point=[&](float x,float y,float z){return Vec3{s.x+x/32,ground+y/32,s.y+z/32};};
		const auto box=[&](float x0,float y0,float z0,float x1,float y1,float z1,unsigned colour){if(x0>=x1 || y0>=y1 || z0>=z1 || colour>32){valid=false;return;}const auto rgba=colour==32?owner:colours[colour];const std::array<Vec3,8> p{{point(x0,y0,z0),point(x0,y0,z1),point(x1,y0,z1),point(x1,y0,z0),point(x0,y1,z0),point(x0,y1,z1),point(x1,y1,z1),point(x1,y1,z0)}};// Each face carries its own [0,1] quad, so an atlas patch can be mapped onto it later.
			constexpr std::array<std::array<float,2>,4> quad{{{0,0},{1,0},{1,1},{0,1}}};
			const auto first=uint32_t(output->indices.size());
			for(const auto f:{std::array<unsigned,4>{4,5,6,7},{3,2,1,0},{0,1,5,4},{1,2,6,5},{2,3,7,6},{3,0,4,7}}){triangle(p[f[0]],p[f[1]],p[f[2]],rgba,quad[0],quad[1],quad[2]);triangle(p[f[0]],p[f[2]],p[f[3]],rgba,quad[0],quad[2],quad[3]);}
			// Faces of one material stay one run, so the groups remain an ordered partition.
			if(groups){const auto added=uint32_t(output->indices.size())-first;if(added){if(!groups->empty() && groups->back().material==colour && groups->back().first_index+groups->back().index_count==first)groups->back().index_count+=added;else groups->push_back({first,added,uint8_t(colour)});}}};
		for(unsigned dy=0;dy<size;++dy)for(unsigned dx=0;dx<size;++dx){const auto &t=*terrain(s.x+dx,s.y+dy);FacilityModel floor{t.key,s.x+dx,s.y+dy,{},hash.Value()};floor.inspection_key=s.key;output=&floor.mesh;groups=&floor.groups;const float x=dx*32,z=dy*32;float low=ground;for(unsigned corner=0;corner<4;++corner)low=std::min(low,WorldTransform::TileCorner(t.x,t.y,t.base_height,t.slope,corner).y);
			if(s.type_id==3){
				// Follow the original ground triangles, never flatten bought sloped land.
				const auto mesh=Landscape::BuildTerrain({&t,1},{t.x/16,t.y/16},root.width,root.height);if(!mesh)return {};const auto raised=[](Vec3 p){p.y+=1.f/32;return p;};
				for(size_t i=0;i<mesh->indices.size();i+=3){const auto a=mesh->vertices[mesh->indices[i]].position,b=mesh->vertices[mesh->indices[i+1]].position,c=mesh->vertices[mesh->indices[i+2]].position;triangle(raised(a),raised(b),raised(c),colours[25]);triangle(c,b,a,colours[25]);}
				for(unsigned i=0;i<4;++i){const auto a=WorldTransform::TileCorner(t.x,t.y,t.base_height,t.slope,i),b=WorldTransform::TileCorner(t.x,t.y,t.base_height,t.slope,(i+1)%4);triangle(a,raised(b),b,colours[25]);triangle(a,raised(a),raised(b),colours[25]);}
				float anchor=-INFINITY;for(size_t i=0;i<mesh->indices.size();i+=3)if(const auto hit=Picking::RayTriangle({{s.x+.5f,ground+1,s.y+.5f},{0,-1,0}},mesh->vertices[mesh->indices[i]].position,mesh->vertices[mesh->indices[i+1]].position,mesh->vertices[mesh->indices[i+2]].position))anchor=std::max(anchor,hit->point.y);if(!std::isfinite(anchor))return {};ground=anchor+1.f/32;
			}else{
				box(x,(low-ground)*32,z,x+32,1,z+32,s.type_id==2?20:26);
				if(s.type_id==4 && s.animation_frame<3){const unsigned stage=s.animation_frame;const bool castle=root.presentation->climate==3;const float h=3+stage*4;
					// The four native ground parts stay separate for transparency and picking.
					box(x+5,1,z+5,x+27,h,z+27,castle?28:4);box(x+4,h,z+4,x+28,h+1,z+28,32);
					if(castle)box(x+4,1,z+4,x+8,h+6,z+8,28);
				}
			}
			if(!valid || (admitted && !Scene::ValidateMeshDescriptor(floor.mesh)))return {};if(admitted)models.push_back(std::move(floor));
		}
		output=&upper.mesh;groups=&upper.groups;
		if(s.type_id==0){
			// Four uninterrupted legs and sparse crossbars retain the open transmitter silhouette.
			for(float x:{11.f,20.f})for(float z:{11.f,20.f})box(x,1,z,x+1,64,z+1,15);
			const unsigned bands=std::clamp(budget/80,1u,2u);for(unsigned band=0;band<bands;++band){const float y=32+band*30.f;box(11,y,11,21,y+1,12,15);box(11,y,20,21,y+1,21,15);box(11,y,12,12,y+1,20,15);box(20,y,12,21,y+1,20,15);}
			box(15,64,15,17,78,17,15);box(14,75,14,18,77,18,16);box(3,1,22,10,7,29,4);
		}else if(s.type_id==1){
			// The lighthouse stays square by decision of 7. 11. 2026, not for want of trying. It is the one
			// object whose faces are bound to real OpenGFX atlas patches, and BindFacilitySurfaces admits
			// only axis-aligned faces (W44-009). A round tower was built and reverted: keeping the actual
			// source pixels on this surface was chosen over the low-poly silhouette.
			const unsigned bands=std::clamp(budget/40,1u,5u);for(unsigned band=0;band<bands;++band){const float r=9-band*3.5f/bands;box(16-r,1+band*35.f/bands,16-r,16+r,1+(band+1)*35.f/bands,16+r,band%2?4:29);}box(8,36,8,24,38,24,23);box(10,38,10,22,46,22,21);for(float x:{10.f,21.f})for(float z:{10.f,21.f})box(x,38,z,x+1,46,z+1,23);box(8,46,8,24,48,24,23);box(11,48,11,21,50,21,23);box(15,50,15,17,53,17,15);
		}else if(s.type_id==2){
			box(8,1,8,24,3,24,28);box(10,3,10,22,7,22,32);box(12,7,13,15,14,17,30);box(17,7,13,20,14,17,30);box(11,14,12,21,21,18,30);box(13,21,13,19,27,19,30);box(7,15,13,11,18,17,30);box(21,17,13,25,20,17,30);
		}else if(s.type_id==3){
			box(15,0,15,16,10,16,15);box(16,6,15,23,10,16,32);
		}else if(s.animation_frame>=2){const unsigned stage=s.animation_frame;const bool castle=root.presentation->climate==3;
			for(unsigned part=0;part<3;++part){const float x=(part%2)*32,z=(part/2)*32;const float h=castle?(part?7:stage==2?14:stage==3?16:30):stage==2?14:stage==3?std::array<float,3>{20,9,23}[part]:std::array<float,3>{42,46,6}[part];
				if(stage==2){box(x+4,1,z+4,x+28,h,z+5,32);box(x+4,1,z+5,x+5,h,z+28,32);continue;}
				box(x+5,1,z+5,x+27,h,z+27,castle?28:4);box(x+4,h,z+4,x+28,h+2,z+28,32);box(x+8,h+2,z+8,x+24,h+3,z+24,23);
				// Whole HQ core: four floors + three stepped buildings = 156 triangles;
				// Toyland's six silhouette towers raise its structural floor to 228.
				if(!castle && budget>=156+48*(part+1)){const float y=h*.5f;box(x+8,y,z+4,x+24,y+2,z+5,21);box(x+8,y,z+27,x+24,y+2,z+28,21);box(x+4,y,z+8,x+5,y+2,z+24,21);box(x+27,y,z+8,x+28,y+2,z+24,21);}
				if(castle)for(float q:{x+4,x+25}){box(q,1,z+4,q+3,h+4,z+7,28);if(budget>=228+24*(part+1))box(q,h+4,z+4,q+3,h+7,z+7,32);}
			}
		}
		if(!valid)return {};if(admitted && !upper.mesh.positions.empty()){if(!Scene::ValidateMeshDescriptor(upper.mesh))return {};models.push_back(std::move(upper));}
	}
	return models;
}
}
