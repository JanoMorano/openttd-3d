/* OpenTTD-3D, GNU GPL version 2. */
#include "industry_presenter.h"
#include "../../3rdparty/nlohmann/json.hpp"
#include "../coordinate.h"
#include "../math/object_frustum.h"
#include "../snapshot/content_hash.h"
namespace World3D::Frontend {
bool IsVoxelIndustry(const Snapshot::StructureRecord &s){return s.kind==Snapshot::StructureClass::Industry;}
Backend::Result<IndustryAppearance> ReadIndustryAppearance(std::string_view bytes) {
	try {
		const auto need=[](bool okay){if(!okay)throw std::invalid_argument("invalid base industry appearance");};need(bytes.size()<=1024*1024);const auto j=nlohmann::json::parse(bytes);need(j.is_object() && j.size()==5 && j.at("schema_version")==1 && j.at("kind")=="voxel-base-industries");
		const auto number=[&](const auto &v,unsigned limit){need(v.is_number_integer() && v>=0 && v<=limit);return v.template get<uint8_t>();};
		const auto sprite=[&](const auto &v){need(v.is_string());const auto text=v.template get<std::string>();need(text.size()<=64 && text.starts_with("0x"));size_t end=0;const auto id=std::stoul(text,&end,0);need(id<=65535);const auto suffix=text.substr(end);need(suffix.empty() || suffix==" | (1 << PALETTE_MODIFIER_COLOUR)");return std::pair{uint16_t(id),!suffix.empty()};};
		IndustryAppearance out;const auto &palette=j.at("colours"),&tiles=j.at("tiles");need(palette.is_array() && palette.size()==32 && tiles.is_array() && tiles.size()==175);
		for(unsigned i=0;i<32;++i){need(palette[i].is_array() && palette[i].size()==4);for(unsigned c=0;c<4;++c)out.colours[i][c]=number(palette[i][c],255);need(out.colours[i][3]==255);}
		for(unsigned id=0;id<175;++id){const auto &value=tiles[id];need(value.is_object() && value.size()==5 && value.at("id")==id && value.at("family").is_string() && value.at("anim_state").is_boolean());auto &tile=out.tiles[id];tile.family=value.at("family").get<std::string>();need(!tile.family.empty() && tile.family.size()<=128);tile.animated=value.at("anim_state").get<bool>();tile.module=static_cast<IndustryModule>(number(value.at("module"),28));const auto &draws=value.at("draws");need(draws.is_array() && draws.size()==4);
			for(unsigned state=0;state<4;++state){const auto &a=draws[state];need(a.is_array() && a.size()==10);auto &draw=tile.draws[state];draw.x=number(a[0],15);draw.z=number(a[1],15);draw.width=number(a[2],16);draw.length=number(a[3],16);draw.height=number(a[4],127);draw.procedure=number(a[5],5);need(draw.width && draw.length && draw.x+draw.width<=16 && draw.z+draw.length<=16 && a[7]=="PAL_NONE" && a[9]=="PAL_NONE");std::tie(draw.ground_sprite,draw.ground_recolour)=sprite(a[6]);std::tie(draw.building_sprite,draw.building_recolour)=sprite(a[8]);}
		}
		const auto &animation=j.at("animations");need(animation.is_object() && animation.size()==6);
		const auto copy_sequence=[&](const char *name,auto &target){const auto &values=animation.at(name);need(values.is_array() && values.size()==target.size());for(size_t i=0;i<target.size();++i){
			if constexpr(std::is_integral_v<std::remove_cvref_t<decltype(target[i])>>)target[i]=number(values[i],255);
			else{need(values[i].is_array() && values[i].size()==target[i].size());for(size_t c=0;c<target[i].size();++c){const auto &v=values[i][c];const bool signed_x=std::is_same_v<std::remove_cvref_t<decltype(target[i][c])>,int16_t> && c==0;need(v.is_number_integer() && v>=(signed_x?-512:0) && v<=(signed_x?512:255));target[i][c]=v.template get<int>();}}
		}};
		copy_sequence("sugar",out.sugar);copy_sequence("toys",out.toys);copy_sequence("toffee",out.toffee);copy_sequence("bubbles",out.bubbles);copy_sequence("piles",out.piles);copy_sequence("sparks",out.sparks);return out;
	}catch(const std::exception &e){return Backend::Error(Backend::ErrorCategory::InvalidData,e.what());}
}
using IndustryBounds=std::map<RenderObjectKey,std::optional<Bounds3>>;
using IndustryChunkBounds=std::map<Snapshot::ChunkAddress,IndustryBounds>;
static std::optional<std::vector<FacilityModel>> BuildVoxelIndustriesPrepared(const Snapshot::WorldSnapshot &root,const IndustryAppearance &art,const GeometryView &view,const IndustryBounds *previous,IndustryChunkBounds *receipt,bool validation_only=false) {
	if(root.schema_version!=Snapshot::SchemaVersion || !root.world_epoch || !root.revision || !root.width || !root.height || !root.chunks)return {};
	const auto frustum=ObjectFrustum::Build(view.object_view_projection,view.admission_margin);if(!frustum)return {};
	std::array<std::array<float,4>,32> colours;for(unsigned i=0;i<32;++i)for(unsigned c=0;c<4;++c){const float v=art.colours[i][c]/255.f;colours[i][c]=c==3?v:v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f);}
	for(const auto &[address,chunk]:*root.chunks)if(!chunk.terrain || !chunk.structures)return {};
	std::vector<FacilityModel> models;std::map<RenderObjectKey,FacilityModel> uppers;std::map<RenderObjectKey,Snapshot::ContentHasher> hashes;
	IndustryBounds bounds=previous?*previous:IndustryBounds{};
	const bool transparent=root.presentation && (root.presentation->transparency&(1u<<3));
	if(previous)std::erase_if(bounds,[&](const auto &entry){return !entry.second || !frustum->Intersects(*entry.second);});
	// Validate every recipe before admission; the second pass emits whole logical groups.
	for(unsigned pass=previous?1:view.object_view_projection?0:1;pass<2;++pass){
	const bool bounds_only=pass==0;std::map<RenderObjectKey,uint32_t> types;std::set<uint64_t> seen;
	for(const auto &[address,chunk]:*root.chunks)for(const auto &s:*chunk.structures){
		if(!IsVoxelIndustry(s))continue;if(s.x>=root.width || s.y>=root.height)return {};if(s.x/16!=address.x || s.y/16!=address.y)continue;
		if(!bounds_only && view.object_view_projection && !bounds.contains(s.key))continue;
		const uint64_t cell=uint64_t(s.y)*root.width+s.x;const auto ground_at=std::ranges::find_if(*chunk.terrain,[&](const auto &tile){return tile.x==s.x && tile.y==s.y;});
		if(!s.key.IsValid() || s.key.category!=RenderObjectCategory::Industry || s.type_id>=37 || s.industry_gfx>=175 || s.construction_state>3 || s.random_colour>15 || s.footprint_x!=1 || s.footprint_y!=1 || !seen.insert(cell).second || ground_at==chunk.terrain->end())return {};
		const auto [type,new_type]=types.emplace(s.key,s.type_id);if(!new_type && type->second!=s.type_id)return {};const auto &t=*ground_at;if(t.tile_class!=Snapshot::TileClass::Industry || !t.key.IsValid() || t.key.category!=RenderObjectCategory::Tile || t.key.authoritative_id!=cell)return {};
		if(bounds_only && receipt)receipt->try_emplace(address);
		const auto &tile=art.tiles[s.industry_gfx];const unsigned selector=tile.animated?s.animation_frame&3:s.construction_state;const auto &draw=tile.draws[selector];if(!draw.width || !draw.length || draw.x+draw.width>16 || draw.z+draw.length>16 || uint8_t(tile.module)>28 || draw.procedure>5)return {};
		const auto quality=root.presentation?root.presentation->voxel_detail:3;const auto lod=view.Lod(s.x,s.y);const unsigned budget=GeometryBudget(200,quality,lod);
		float ground=0,low=INFINITY;for(unsigned c=0;c<4;++c){const float y=WorldTransform::TileCorner(s.x,s.y,t.base_height,t.slope,c).y;ground=std::max(ground,y);low=std::min(low,y);}
		auto *group_bounds=bounds_only?&bounds[s.key]:nullptr;
		Scene::MeshDescriptor *output=nullptr;bool base=false,valid=true;
		const auto point=[&](float x,float y,float z){return Vec3{s.x+(base?x/32:draw.x/16.f+x/32*draw.width/16.f),ground+y/32,s.y+(base?z/32:draw.z/16.f+z/32*draw.length/16.f)};};
		const auto box=[&](float x0,float y0,float z0,float x1,float y1,float z1,unsigned colour){
			if(x0>=x1 || y0>=y1 || z0>=z1 || colour>=32){valid=false;return;}
			if(bounds_only){
				const auto a=point(x0,y0,z0),b=point(x1,y1,z1);const float dx=b.x-a.x,dy=b.y-a.y,dz=b.z-a.z;
				// Collapsed or nonfinite world faces would produce invalid mesh normals.
				if(!IsFinite(a) || !IsFinite(b) || !(dx>0 && dy>0 && dz>0)){valid=false;return;}
				for(float area:{dx*dy,dx*dz,dy*dz})if(!(area>0) || !std::isfinite(area)){valid=false;return;}
				const auto expand=[&](std::optional<Bounds3> &target){if(!target)target=Bounds3{a,b};else{auto &bound=*target;bound.min={std::min(bound.min.x,a.x),std::min(bound.min.y,a.y),std::min(bound.min.z,a.z)};bound.max={std::max(bound.max.x,b.x),std::max(bound.max.y,b.y),std::max(bound.max.z,b.z)};}};
				expand(*group_bounds);if(receipt)expand((*receipt)[address][s.key]);
				return;
			}
			auto &mesh=*output;const std::array<Vec3,8> p{{point(x0,y0,z0),point(x0,y0,z1),point(x1,y0,z1),point(x1,y0,z0),point(x0,y1,z0),point(x0,y1,z1),point(x1,y1,z1),point(x1,y1,z0)}};
			for(const auto face:{std::array<unsigned,4>{4,5,6,7},{3,2,1,0},{0,1,5,4},{1,2,6,5},{2,3,7,6},{3,0,4,7}}){const auto a=p[face[0]],b=p[face[1]],c=p[face[2]];const Vec3 u{b.x-a.x,b.y-a.y,b.z-a.z},v{c.x-a.x,c.y-a.y,c.z-a.z};Vec3 n{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};const float length=std::hypot(n.x,n.y,n.z);n={n.x/length,n.y/length,n.z/length};
				for(auto tri:{std::array<unsigned,3>{0,1,2},{0,2,3}})for(auto index:tri){const auto position=p[face[index]];if(mesh.positions.empty())mesh.bounds={position,position};else{mesh.bounds.min={std::min(mesh.bounds.min.x,position.x),std::min(mesh.bounds.min.y,position.y),std::min(mesh.bounds.min.z,position.z)};mesh.bounds.max={std::max(mesh.bounds.max.x,position.x),std::max(mesh.bounds.max.y,position.y),std::max(mesh.bounds.max.z,position.z)};}mesh.indices.push_back(uint32_t(mesh.positions.size()));mesh.positions.push_back(position);mesh.normals.push_back(n);mesh.uv0.push_back({0,0});mesh.colours.push_back(colours[colour]);mesh.company_mask.push_back(0);}
			}
		};
		// Flat panels: a roof slope, a gable or a tank wall costs two triangles where a box costs twelve.
		const auto panel=[&](unsigned corners,const std::array<std::array<float,3>,4> &local,unsigned colour){
			if(corners<3 || corners>4 || colour>=32){valid=false;return;}
			std::array<Vec3,4> p{};for(unsigned i=0;i<corners;++i)p[i]=point(local[i][0],local[i][1],local[i][2]);
			for(unsigned i=0;i<corners;++i)if(!IsFinite(p[i])){valid=false;return;}
			const Vec3 u{p[1].x-p[0].x,p[1].y-p[0].y,p[1].z-p[0].z},v{p[2].x-p[0].x,p[2].y-p[0].y,p[2].z-p[0].z};
			Vec3 n{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};const float length=std::hypot(n.x,n.y,n.z);
			if(!std::isfinite(length) || length==0){valid=false;return;}
			if(bounds_only){
				Bounds3 reach{p[0],p[0]};
				for(unsigned i=1;i<corners;++i){reach.min={std::min(reach.min.x,p[i].x),std::min(reach.min.y,p[i].y),std::min(reach.min.z,p[i].z)};reach.max={std::max(reach.max.x,p[i].x),std::max(reach.max.y,p[i].y),std::max(reach.max.z,p[i].z)};}
				const auto expand=[&](std::optional<Bounds3> &target){if(!target)target=reach;else{auto &bound=*target;bound.min={std::min(bound.min.x,reach.min.x),std::min(bound.min.y,reach.min.y),std::min(bound.min.z,reach.min.z)};bound.max={std::max(bound.max.x,reach.max.x),std::max(bound.max.y,reach.max.y),std::max(bound.max.z,reach.max.z)};}};
				expand(*group_bounds);if(receipt)expand((*receipt)[address][s.key]);
				return;
			}
			n={n.x/length,n.y/length,n.z/length};auto &mesh=*output;
			for(unsigned i=2;i<corners;++i)for(const unsigned index:{0u,i-1,i}){const auto position=p[index];
				if(mesh.positions.empty())mesh.bounds={position,position};else{mesh.bounds.min={std::min(mesh.bounds.min.x,position.x),std::min(mesh.bounds.min.y,position.y),std::min(mesh.bounds.min.z,position.z)};mesh.bounds.max={std::max(mesh.bounds.max.x,position.x),std::max(mesh.bounds.max.y,position.y),std::max(mesh.bounds.max.z,position.z)};}
				mesh.indices.push_back(uint32_t(mesh.positions.size()));mesh.positions.push_back(position);mesh.normals.push_back(n);mesh.uv0.push_back({0,0});mesh.colours.push_back(colours[colour]);mesh.company_mask.push_back(0);
			}
		};
		// A faceted drum: the low-poly answer to a silo or a tank, cheaper than the stack of boxes it replaces.
		const auto cylinder=[&](float cx,float cz,float y0,float y1,float r0,float r1,unsigned sides,unsigned colour){
			sides=std::clamp(sides,4u,10u);
			std::array<std::array<float,2>,10> low{},high{};
			for(unsigned i=0;i<sides;++i){const float a=6.283185307f*i/sides,c=std::cos(a),s2=std::sin(a);
				low[i]={cx+c*r0,cz+s2*r0};high[i]={cx+c*r1,cz+s2*r1};}
			for(unsigned i=0;i<sides;++i){const unsigned j=(i+1)%sides;
				panel(4,{{{low[j][0],y0,low[j][1]},{low[i][0],y0,low[i][1]},{high[i][0],y1,high[i][1]},{high[j][0],y1,high[j][1]}}},colour);}
			for(unsigned i=1;i+1<sides;++i){
				panel(3,{{{high[0][0],y1,high[0][1]},{high[i+1][0],y1,high[i+1][1]},{high[i][0],y1,high[i][1]}}},colour);
				panel(3,{{{low[0][0],y0,low[0][1]},{low[i][0],y0,low[i][1]},{low[i+1][0],y0,low[i+1][1]}}},colour);}
		};
		constexpr unsigned dye[]{9,18,13,16,6,21,11,14,7,12,19,19,10,17,15,29};
		const auto module=tile.module;
		if(!(draw.ground_sprite==4061 && t.water!=Snapshot::WaterClass::Unknown)){
			FacilityModel floor{t.key,s.x,s.y,{},{}};floor.inspection_key=s.key;output=&floor.mesh;base=true;
			if(!bounds_only){Snapshot::ContentHasher hash;hash.Add(quality);hash.Add(lod);hash.Add(t.key);hash.Add(t.base_height);hash.Add(t.slope);hash.Add(draw.ground_sprite);hash.Add(draw.ground_recolour);if(draw.ground_recolour)hash.Add(s.random_colour);floor.signature=hash.Value();}
			const auto g=draw.ground_sprite;const unsigned colour=draw.ground_recolour?dye[s.random_colour]:g==2077 || g==3981?26:g==3924?25:g>=2022 && g<=2025?25:20;
			box(0,(low-ground)*32,0,32,1,32,colour);
			// Ground-layer art is opaque even when upper industrial buildings hide.
			if(g>=4721 && g<=4728){box(2,1,2,30,9,30,13);box(4,9,4,28,10,28,27);for(float x:{2.f,27.f})box(x,9,2,x+3,13,30,13);for(float z:{2.f,27.f})box(5,9,z,27,13,z+3,13);}
			else if(g==2269){box(4,1,4,14,15,14,24);box(18,1,17,27,6,27,25);}
			else if(g>=2215 && g<=2328){const bool small=g==2248 || g==2272;const float height=small?2:5;for(unsigned step=0;step<3;++step){const float inset=2+step*3,top=std::max(2.f,height-step);box(inset,1,2,32-inset,top,5,25);box(inset,1,27,32-inset,top,30,0);}box(3,1,6,6,height,26,25);}
			else if(g>=4769 && g<=4771){for(unsigned step=0;step<3;++step)box(5+step*3,1,5+step*3,27-step*3,4+step*2,27-step*3,16);}
			if(!valid)return {};if(!bounds_only){if(!Scene::ValidateMeshDescriptor(floor.mesh))return {};models.push_back(std::move(floor));}
		}
		// OpenGFX2099 is an explicitly verified transparent1x1placeholder.
		if(draw.building_sprite==0 || draw.building_sprite==2099)continue;
		base=false;
		if(!bounds_only){auto [at,added]=uppers.try_emplace(s.key,FacilityModel{s.key,s.x,s.y,{},{}});auto &model=at->second;model.x=std::min(model.x,s.x);model.y=std::min(model.y,s.y);output=&model.mesh;auto &hash=hashes[s.key];hash.Add(quality);hash.Add(lod);std::apply([&](const auto &...v){(hash.Add(v),...);},Snapshot::ContentFields(s));hash.Add(t.base_height);hash.Add(t.slope);if(draw.procedure)hash.Add(transparent);}
		const unsigned wall=draw.building_recolour?dye[s.random_colour]:module>=IndustryModule::CandyTrees?13:4;const float h=std::max(6.f,float(draw.height));unsigned phase=tile.animated?3:selector;
		if(!tile.animated)for(unsigned i=selector+1;i<4;++i){const auto &other=tile.draws[i];if(other.building_sprite==draw.building_sprite && other.x==draw.x && other.z==draw.z && other.width==draw.width && other.length==draw.length && other.height==draw.height)phase=i;}
		// Low-poly shed: plinth, body, cornice and a real pitched roof with eaves, as the town houses have.
		const auto shed=[&](unsigned colour){
			const float eaves=std::max(4.f,h-3),m=16,a0=1.5f,a1=30.5f,b0=1.5f,b1=30.5f;
			box(2,1,2,30,3,30,20);box(3,3,3,29,eaves,29,colour);box(2,eaves-1,2,30,eaves,30,23);
			panel(4,{{{a0,eaves,b0},{a0,eaves,b1},{m,h,b1},{m,h,b0}}},15);
			panel(4,{{{a1,eaves,b1},{a1,eaves,b0},{m,h,b0},{m,h,b1}}},15);
			panel(3,{{{29,eaves,3},{3,eaves,3},{m,h,3}}},colour);
			panel(3,{{{3,eaves,29},{29,eaves,29},{m,h,29}}},colour);
			box(11,1,2,21,std::min(9.f,eaves-1),3,23);if(h>12 && budget>=150)box(5,eaves*.5f,2,27,eaves*.5f+3,3,21);
		};
		// A faceted crown, the same bipyramid the parks use, so a plantation reads like the forest does.
		const auto crown=[&](float cx,float cy,float cz,float radius,float rise,unsigned colour){
			const std::array<std::array<float,2>,4> ring{{{cx+radius,cz},{cx,cz+radius},{cx-radius,cz},{cx,cz-radius}}};
			for(unsigned i=0;i<4;++i){const auto &a=ring[i],&b=ring[(i+1)%4];
				panel(3,{{{b[0],cy,b[1]},{a[0],cy,a[1]},{cx,cy+rise,cz}}},colour);
				panel(3,{{{a[0],cy,a[1]},{b[0],cy,b[1]},{cx,cy-rise,cz}}},colour);}
		};
		// A drum with a domed cap instead of three stacked boxes: rounder and cheaper at the same time.
		const auto tank=[&](float x,float z,float y,float radius,float height,unsigned colour){
			const unsigned sides=budget>=150?8u:6u;
			cylinder(x,z,y,y+height,radius,radius,sides,colour);
			cylinder(x,z,y+height,y+height+2,radius*.74f,radius*.28f,sides,15);
		};
		if(s.industry_gfx>=26 && s.industry_gfx<=28){
			// W43 owns the two transport decks, supports and landing markings.
			if(s.industry_gfx==26){box(7,20,7,25,40,25,15);box(6,40,6,26,43,26,16);}
			if(s.industry_gfx==27){box(7,20,7,25,40,25,15);for(float x:{3.f,7.f})for(float z:{3.f,7.f})box(x,54,z,x+2,94,z+2,16);for(float y=60;y<94;y+=budget>=150?24:48)box(3,y,3,9,y+1,9,16);}
			if(s.industry_gfx==28){for(float x:{2.f,27.f})for(float z:{2.f,27.f})box(x,1,z,x+3,52,z+3,15);box(0,52,0,32,54,32,16);for(float x:{6.f,12.f})for(float z:{12.f,18.f})box(x,54,z,x+2,112,z+2,16);for(float y=60;y<112;y+=budget>=150?32:64)box(6,y,12,14,y+1,20,16);box(6,112,12,28,115,16,16);box(26,80,13,27,112,14,23);box(5,115,11,15,117,21,16);}
		} else if(phase<2 && !draw.procedure){
			box(2,1,2,30,3,30,20);if(phase==0){box(5,3,5,14,4,12,4);box(20,3,20,27,5,27,24);}else{for(float x:{3.f,27.f})for(float z:{3.f,27.f})box(x,3,z,x+2,h,z+2,24);for(float y=5;y<h;y+=std::max(7.f,h/(budget>=150?2:1))){box(3,y,3,29,y+1,5,24);box(3,y,27,29,y+1,29,24);}}
		} else if(module==IndustryModule::Headframe){
			box(3,1,3,29,4,29,20);for(float x:{6.f,23.f})for(float z:{6.f,23.f})box(x,4,z,x+3,h-3,z+3,15);for(float y=8;y<h-3;y+=std::max(8.f,h/(budget>=150?2:1))){box(6,y,6,26,y+2,9,15);box(6,y,23,26,y+2,26,15);}box(5,h-3,5,27,h,27,wall);const float pose=selector;box(12+pose,5,12,15+pose,h-3,15,23);box(3,4,4,8,9,11,24);
		} else if(module==IndustryModule::Pit){
			const unsigned tiers=budget>=150?2:1;for(unsigned step=0;step<tiers;++step){const float a=2+step*6,top=2+(tiers-step)*h/(tiers+1);box(a,1,a,32-a,top,a+3,0);box(a,1,29-a,32-a,top,32-a,0);box(a,1,a+3,a+3,top,29-a,0);box(29-a,1,a+3,32-a,top,29-a,0);}box(12,1,12,20,2,20,23);
		} else if(module==IndustryModule::Trees || module==IndustryModule::CandyTrees){
			for(float x:{6.f,22.f})for(float z:{6.f,22.f}){box(x,1,z,x+2,h*.55f,z+2,24);
				const unsigned lobes=budget>=150?2u:1u;const unsigned leaf=module==IndustryModule::CandyTrees?13:31;
				for(unsigned level=0;level<lobes;++level)crown(x+1,h*.62f+level*h*.16f,z+1,6.f-level*1.8f,h*.2f-level*.04f*h,leaf);
				if(s.industry_gfx==116)box(x+2,h*.5f,z+2,x+4,h*.5f+2,z+4,10);}
		} else if(module==IndustryModule::Tank || module==IndustryModule::WaterTank || module==IndustryModule::Silo){
			for(float x:{3.f,26.f})for(float z:{3.f,26.f})box(x,1,z,x+2,std::max(3.f,h*.2f),z+2,15);tank(16,16,std::max(3.f,h*.2f),12,h*.7f,module==IndustryModule::WaterTank?7:wall);box(2,h*.4f,14,5,h*.4f+3,18,15);
		} else if(module==IndustryModule::Pump || module==IndustryModule::ColaWell){
			box(2,1,2,30,3,30,20);box(12,3,10,19,h*.55f,22,15);const float pose=module==IndustryModule::Pump?float(draw.building_sprite-2174):float(selector);for(unsigned step=0;step<5;++step)box(4+step*4,h*.5f+step*pose*.25f,13,9+step*4,h*.5f+step*pose*.25f+2,18,module==IndustryModule::ColaWell?19:wall);box(25,3,14,27,h*.5f+pose+3,16,15);box(3,3,5,11,8,11,23);
		} else if(module==IndustryModule::Boiler){
			box(2,1,3,30,6,29,wall);for(float x:{7.f,22.f}){box(x,6,9,x+4,h-2,15,wall);box(x-1,h-2,8,x+5,h,16,23);}box(3,6,22,29,10,27,15);
		} else if(module==IndustryModule::Transformer){
			box(2,1,2,30,3,30,20);for(float x:{5.f,14.f,23.f}){box(x,3,5,x+3,h*.55f,27,15);for(float z:{7.f,19.f}){box(x-1,h*.55f,z,x+4,h*.65f,z+5,23);box(x,h*.65f,z+1,x+3,h*.8f,z+4,15);}}box(3,h*.82f,8,29,h*.82f+1,9,23);
		} else if(module==IndustryModule::Logs){
			for(unsigned level=0;level<(budget>=150?3u:1u);++level)for(unsigned row=0;row<4-level;++row)box(3+level*2+row*6,1+level*4,3,8+level*2+row*6,5+level*4,29,24);box(2,1,2,30,2,30,25);
		} else if(module==IndustryModule::Barn){
			// The barn keeps the shed's own ridge; a hayloft door marks the gable instead of a stack of slabs.
			shed(wall);box(5,1,2,8,std::min(10.f,h-2),3,29);
			if(budget>=150)box(14,std::max(4.f,h-7),2,18,std::max(6.f,h-4),3,29);
		} else if(module==IndustryModule::Batteries){
			for(float x:{5.f,20.f})for(float z:{5.f,20.f}){box(x,1,z,x+7,h-3,z+7,23);box(x,h-6,z,x+7,h-3,z+7,16);box(x+2,h-3,z+2,x+5,h,z+5,15);}
		} else if(module==IndustryModule::ToyFactory || module==IndustryModule::BubbleGenerator || module==IndustryModule::ToffeeQuarry || module==IndustryModule::SugarMine){
			box(2,1,2,30,3,30,20);box(3,3,4,12,h*.65f,28,wall);box(20,3,4,29,h*.65f,28,wall);box(3,h*.65f,4,29,h*.72f,28,15);box(7,h*.72f,8,25,h*.82f,24,wall);if(module==IndustryModule::BubbleGenerator)tank(16,14,3,5,h*.65f,wall);if(module==IndustryModule::SugarMine)box(11,3,9,21,9,26,16);
		} else if(module==IndustryModule::PlasticFountain){
			box(2,1,2,30,4,30,13);box(4,4,4,28,5,28,27);const float rise=float((s.industry_gfx-148)%8);for(float x:{9.f,20.f}){box(x,5,14,x+3,h-rise,17,wall);box(x-2,h-rise,12,x+5,h-rise+2,19,wall);}
		} else if(module==IndustryModule::Crane || module==IndustryModule::Conveyor){
			box(2,1,2,30,3,30,20);const unsigned steps=budget>=150?4:2;for(unsigned step=0;step<steps;++step){const float y=3+step*(h-5)/steps;box(3+step*24.f/steps,y,10,3+(step+1)*24.f/steps,y+2,22,15);}box(25,3,11,28,h,14,wall);box(4,3,11,7,8,14,wall);
		} else if(module==IndustryModule::Yard){
			box(2,1,2,30,2,30,25);box(4,2,4,14,6,14,24);box(17,2,15,27,8,26,15);
		} else {
			shed(wall);
			if(module==IndustryModule::Mill){box(4,h,4,8,h+8,8,4);box(24,h,22,28,h+12,26,4);box(8,3,29,25,8,31,15);}
			if(module==IndustryModule::Processing){box(5,h,5,10,h+10,10,4);tank(22,22,h,5,8,15);box(3,3,29,29,7,31,15);}
			if(module==IndustryModule::Office && h>9 && budget>=100)box(5,4,2,25,6,3,21);
			if(module==IndustryModule::SweetFactory){tank(8,8,h,5,10,13);box(20,h,20,25,h+12,25,29);box(18,h+8,18,27,h+10,27,13);}
			if(module==IndustryModule::FizzyFactory){for(float x:{6.f,20.f})tank(x,20,h,4,12,7);box(3,h,3,29,h+2,9,16);}
			if(module==IndustryModule::ToyShop){box(3,5,0,29,8,3,16);box(5,1,1,25,5,3,21);box(12,h,12,20,h+5,20,13);}
		}
		if(draw.procedure && !transparent){const bool completed=s.construction_state==3;const unsigned frame=s.animation_frame;
			if(draw.procedure==1 && completed){if(frame>=art.sugar.size())return {};const auto &v=art.sugar[frame];if(v[3]<0 || v[3]>int(art.piles.size()))return {};const float x=4+v[0];box(x,12,8,x+2,15,24,15);if(v[2])box(12,16+v[2],12,17,20+v[2],17,29);if(v[3]){const auto &p=art.piles[v[3]-1];box(8+p[0]/4.f,3,18,18+p[0]/4.f,4+v[3]*2,27,16);}}
			if(draw.procedure==2){unsigned offset=0;if(completed){if(frame>=art.toffee.size())return {};offset=art.toffee[frame]==255?0:art.toffee[frame];}box(6+offset,8,10,9+offset,15,14,16);box(9+offset,12,10,16+offset,15,14,15);box(12+offset,5,12,18+offset,9,18,10);}
			if(draw.procedure==3){box(13,3,24,19,5,30,15);box(14,5,25,18,8,29,15);if(completed){if(frame>=art.bubbles.size())return {};const float y=12+(86-art.bubbles[frame]);box(13,y,24,19,y+6,30,7);box(14,y+6,25,18,y+7,29,21);}}
			if(draw.procedure==4){if(frame>=art.toys.size())return {};const auto &v=art.toys[frame];if(v[1]!=255){const float x=4+(50-v[0])/2.f;box(x,3,10,x+4,8,16,0);}if(v[2]!=255){const float x=22-v[2]*2;box(x,3,20,x+4,10,24,15);box(x+1,10,21,x+3,13,23,16);}const float y=30-v[3]/2.f;box(12,y,12,20,y+4,20,15);box(15,y+4,15,17,h-2,17,23);}
			if(draw.procedure==5 && completed && frame>0 && frame<7){const auto &p=art.sparks[frame-1];const float x=5+p[0],y=h*.65f+p[1]/4.f;box(x,y,12,x+2,y+2,14,16);box(x-1,y+1,11,x+3,y+2,15,29);}
		}
		if(!valid)return {};
	}
	if(bounds_only){if(validation_only)return std::vector<FacilityModel>{};std::erase_if(bounds,[&](const auto &entry){return !entry.second || !frustum->Intersects(*entry.second);});}
	}
	for(auto &[key,model]:uppers){if(!Scene::ValidateMeshDescriptor(model.mesh))return {};model.signature=hashes.at(key).Value();models.push_back(std::move(model));}return models;
}
std::optional<std::vector<FacilityModel>> BuildVoxelIndustries(const Snapshot::WorldSnapshot &root,const IndustryAppearance &art,const GeometryView &view) {
	return BuildVoxelIndustriesPrepared(root,art,view,nullptr,nullptr);
}
std::optional<std::vector<FacilityModel>> IndustryComponentCache::Prepare(const std::shared_ptr<const Snapshot::WorldSnapshot> &root,const GeometryView &view) {
	if(!root || !root->chunks)return {};
	if(!view.object_view_projection){this->Clear();return BuildVoxelIndustries(*root,this->appearance,view);}
	if(this->source!=root){
		IndustryChunkBounds receipt;auto models=BuildVoxelIndustriesPrepared(*root,this->appearance,view,nullptr,&receipt);if(!models)return {};
		std::map<Snapshot::ChunkAddress,Entry> next;for(auto &[address,bounds]:receipt)next[address].lods[view.Lod(address.x*16,address.y*16)]=std::move(bounds);
		this->entries=std::move(next);this->source=root;return models;
	}
	// Validate only owner chunks that have not yet used the requested LOD. Static
	// cross-chunk identity/type checks were completed for this immutable source.
	auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>();
	for(const auto &[address,entry]:this->entries)if(!entry.lods[view.Lod(address.x*16,address.y*16)])chunks->emplace(address,root->chunks->at(address));
	if(!chunks->empty()){
		auto part=*root;part.chunks=std::move(chunks);IndustryChunkBounds receipt;
		if(!BuildVoxelIndustriesPrepared(part,this->appearance,view,nullptr,&receipt,true))return {};
		for(auto &[address,bounds]:receipt)this->entries.at(address).lods[view.Lod(address.x*16,address.y*16)]=std::move(bounds);
	}
	IndustryBounds bounds;
	for(const auto &[address,entry]:this->entries)for(const auto &[key,part]:*entry.lods[view.Lod(address.x*16,address.y*16)])if(part){
		auto &target=bounds[key];if(!target)target=part;else{auto &b=*target;b.min={std::min(b.min.x,part->min.x),std::min(b.min.y,part->min.y),std::min(b.min.z,part->min.z)};b.max={std::max(b.max.x,part->max.x),std::max(b.max.y,part->max.y),std::max(b.max.z,part->max.z)};}
	}
	return BuildVoxelIndustriesPrepared(*root,this->appearance,view,&bounds,nullptr);
}
}
