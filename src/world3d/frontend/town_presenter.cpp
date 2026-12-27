/* OpenTTD-3D, GNU GPL version 2. */
#include "town_presenter.h"
#include "../../3rdparty/nlohmann/json.hpp"
#include "../coordinate.h"
#include "../snapshot/content_hash.h"
#include "../math/object_frustum.h"
namespace World3D::Frontend {
bool IsVoxelTown(const Snapshot::StructureRecord &s) {return s.kind==Snapshot::StructureClass::House;}
Backend::Result<TownAppearance> ReadTownAppearance(std::string_view bytes) {
	try {
		const auto need=[](bool value){if(!value)throw std::invalid_argument("invalid base town appearance");};
		need(bytes.size()<=1024*1024);const auto j=nlohmann::json::parse(bytes);need(j.is_object() && j.size()==4 && j.at("schema_version")==1 && j.at("kind")=="voxel-base-towns");
		const auto integer=[&](const auto &v,unsigned limit){need(v.is_number_integer() && v>=0 && v<=limit);return v.template get<uint8_t>();};
		const auto &palette=j.at("colours"),&houses=j.at("houses");need(palette.is_array() && palette.size()==32 && houses.is_array() && houses.size()==110);TownAppearance out;
		for(unsigned i=0;i<32;++i){need(palette[i].is_array() && palette[i].size()==4);for(unsigned c=0;c<4;++c)out.colours[i][c]=integer(palette[i][c],255);need(out.colours[i][3]==255);}
		for(unsigned id=0;id<110;++id){const auto &r=houses[id];need(r.is_object() && r.size()==9 && r.at("id")==id);auto &h=out.houses[id];h.root=integer(r.at("root"),109);h.family=static_cast<TownFamily>(integer(r.at("family"),25));h.climates=integer(r.at("climates"),15);h.wall=integer(r.at("wall"),31);h.roof=integer(r.at("roof"),31);
			const auto &part=r.at("part"),&size=r.at("size"),&draws=r.at("draws");need(part.is_array() && part.size()==2 && size.is_array() && size.size()==2 && draws.is_array() && draws.size()==16);h.part_x=integer(part[0],1);h.part_y=integer(part[1],1);h.width=integer(size[0],2);h.length=integer(size[1],2);
			if(h.root==id)need(h.width && h.length && !h.part_x && !h.part_y && h.climates);else{need(h.root<id && !h.width && !h.length);const auto &root=out.houses[h.root];need(root.root==h.root && (h.part_x || h.part_y) && h.part_x<root.width && h.part_y<root.length && h.family==root.family);}
			for(unsigned d=0;d<16;++d){const auto &a=draws[d];need(a.is_array() && a.size()==8);auto &v=h.draws[d];v.x=integer(a[0],15);v.z=integer(a[1],15);v.width=integer(a[2],16);v.length=integer(a[3],16);v.height=integer(a[4],127);v.colour=integer(a[5],19);need(v.width && v.length && v.height && v.x+v.width<=16 && v.z+v.length<=16 && a[6].is_number_integer() && a[6]>=0 && a[6]<=65535 && a[7].is_boolean());v.sprite=a[6].get<uint16_t>();v.bare=a[7].get<bool>();}
		}
		for(unsigned id=0;id<110;++id){const auto &r=out.houses[id];if(r.root!=id)continue;std::array<bool,4> parts{};for(unsigned part=id;part<std::min(110u,id+4);++part){const auto &p=out.houses[part];if(p.root!=id)continue;const auto index=p.part_y*2+p.part_x;need(!parts[index]);parts[index]=true;}for(unsigned z=0;z<r.length;++z)for(unsigned x=0;x<r.width;++x)need(parts[z*2+x]);}
		return out;
	}catch(const std::exception &e){return Backend::Error(Backend::ErrorCategory::InvalidData,e.what());}
}
std::optional<std::vector<FacilityModel>> BuildVoxelTowns(const Snapshot::WorldSnapshot &root,const TownAppearance &art,const GeometryView &view) {
	if(root.schema_version!=Snapshot::SchemaVersion || !root.world_epoch || !root.revision || !root.width || !root.height || !root.chunks || (root.presentation && root.presentation->climate>3))return {};
	const auto frustum=ObjectFrustum::Build(view.object_view_projection,view.admission_margin);if(!frustum)return {};
	std::array<std::array<float,4>,32> colours;for(unsigned i=0;i<32;++i)for(unsigned c=0;c<4;++c){const float v=art.colours[i][c]/255.f;colours[i][c]=c==3?v:v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f);}
	for(const auto &[address,chunk]:*root.chunks)if(!chunk.terrain || !chunk.structures)return {};
	const auto terrain=[&](uint32_t x,uint32_t y)->const Snapshot::TerrainRecord *{
		const auto owner=root.chunks->find({x/16,y/16});if(owner==root.chunks->end())return nullptr;
		const auto &tiles=*owner->second.terrain;const auto found=std::ranges::find_if(tiles,[&](const auto &tile){return tile.x==x && tile.y==y;});return found==tiles.end()?nullptr:&*found;
	};
	std::set<RenderObjectKey> seen;std::vector<FacilityModel> models;
	for(const auto &[address,chunk]:*root.chunks)for(const auto &s:*chunk.structures){
		if(!IsVoxelTown(s) || s.x/16!=address.x || s.y/16!=address.y)continue;
		if(!s.key.IsValid() || s.key.category!=RenderObjectCategory::House || s.type_id>=110 || s.orientation>=4 || s.construction_state>=4 || !seen.insert(s.key).second)return {};
		const auto &house=art.houses[s.type_id];if(house.root!=s.type_id || s.footprint_x!=house.width || s.footprint_y!=house.length || uint64_t(s.x)+house.width>root.width || uint64_t(s.y)+house.length>root.height)return {};
		const auto quality=root.presentation?root.presentation->voxel_detail:3;const auto lod=view.Lod(s.x,s.y);const unsigned budget=GeometryBudget(200,quality,lod);
		float ground=0,lowest=INFINITY;Snapshot::ContentHasher hash;hash.Add(quality);hash.Add(lod);std::apply([&](const auto &...v){(hash.Add(v),...);},Snapshot::ContentFields(s));
		for(unsigned y=s.y;y<s.y+house.length;++y)for(unsigned x=s.x;x<s.x+house.width;++x){const auto *at=terrain(x,y);if(!at || at->tile_class!=Snapshot::TileClass::House)return {};const auto &tile=*at;hash.Add(tile.base_height);hash.Add(tile.slope);for(unsigned c=0;c<4;++c){const auto corner_height=WorldTransform::TileCorner(x,y,tile.base_height,tile.slope,c).y;ground=std::max(ground,corner_height);lowest=std::min(lowest,corner_height);}}
		const unsigned draw=s.orientation*4+s.construction_state;float height=0,min_x=64,min_z=64,max_x=0,max_z=0;
		for(unsigned part=s.type_id;part<std::min(110u,s.type_id+4);++part){const auto &p=art.houses[part];if(p.root!=s.type_id)continue;const auto &v=p.draws[draw];height=std::max(height,float(v.height));min_x=std::min(min_x,float(p.part_x*32+v.x*2));min_z=std::min(min_z,float(p.part_y*32+v.z*2));max_x=std::max(max_x,float(p.part_x*32+(v.x+v.width)*2));max_z=std::max(max_z,float(p.part_y*32+(v.z+v.length)*2));}
		const bool admitted=frustum->Intersects({{float(s.x),lowest-3.f/32,float(s.y)},{float(s.x+house.width),ground+std::max(height,15.f)/32,float(s.y+house.length)}});
		const float w=house.width*32,d=house.length*32,h=height;const auto family=house.family;const auto &native=house.draws[draw];const bool glass_tower=native.sprite==0x58f;
		const unsigned wall=native.colour?native.colour:native.sprite==0x591?0:(house.climates==8?std::array<unsigned,4>{6,9,11,14}[s.orientation]:house.wall),roof=house.roof;
		FacilityModel model{s.key,s.x,s.y,{},hash.Value()};auto &mesh=model.mesh;auto *output=&mesh;bool base=false,valid=true;size_t boxes=0;
		const auto point=[&](float x,float y,float z){return Vec3{s.x+(base?x:min_x+x/w*(max_x-min_x))/32,ground+y/32,s.y+(base?z:min_z+z/d*(max_z-min_z))/32};};
		const auto append=[&](const Vec3 &position,const Vec3 &n,unsigned colour){
			auto &mesh=*output;
			if(mesh.positions.empty())mesh.bounds={position,position};else{mesh.bounds.min={std::min(mesh.bounds.min.x,position.x),std::min(mesh.bounds.min.y,position.y),std::min(mesh.bounds.min.z,position.z)};mesh.bounds.max={std::max(mesh.bounds.max.x,position.x),std::max(mesh.bounds.max.y,position.y),std::max(mesh.bounds.max.z,position.z)};}
			mesh.indices.push_back(uint32_t(mesh.positions.size()));mesh.positions.push_back(position);mesh.normals.push_back(n);mesh.uv0.push_back({0,0});mesh.colours.push_back(colours[colour]);mesh.company_mask.push_back(0);
		};
		const auto box=[&](float x0,float y0,float z0,float x1,float y1,float z1,unsigned colour){
			++boxes;
			const std::array<Vec3,8> p{{point(x0,y0,z0),point(x0,y0,z1),point(x1,y0,z1),point(x1,y0,z0),point(x0,y1,z0),point(x0,y1,z1),point(x1,y1,z1),point(x1,y1,z0)}};
			// Preserve recipe validation offscreen without allocating vertex streams.
			if(!admitted) {
				for(const auto point:p)if(!IsFinite(point))valid=false;
				const Vec3 axes{p[3].x-p[0].x,p[4].y-p[0].y,p[1].z-p[0].z};
				for(float area:{axes.x*axes.y,axes.y*axes.z,axes.z*axes.x})if(!std::isfinite(area) || area==0)valid=false;
				return;
			}
			for(const auto face:{std::array<unsigned,4>{4,5,6,7},{3,2,1,0},{0,1,5,4},{1,2,6,5},{2,3,7,6},{3,0,4,7}}){const auto a=p[face[0]],b=p[face[1]],c=p[face[2]];const Vec3 u{b.x-a.x,b.y-a.y,b.z-a.z},v{c.x-a.x,c.y-a.y,c.z-a.z};Vec3 n{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};const float length=std::hypot(n.x,n.y,n.z);n={n.x/length,n.y/length,n.z/length};
				for(auto tri:{std::array<unsigned,3>{0,1,2},{0,2,3}})for(auto index:tri)append(p[face[index]],n,colour);
			}
		};
		// Flat panels: window panes, roof slopes and gable ends cost two triangles instead of a whole box.
		const auto panel=[&](unsigned corners,const std::array<std::array<float,3>,4> &local,unsigned colour){
			++boxes;
			std::array<Vec3,4> p{};for(unsigned i=0;i<corners;++i)p[i]=point(local[i][0],local[i][1],local[i][2]);
			const Vec3 u{p[1].x-p[0].x,p[1].y-p[0].y,p[1].z-p[0].z},v{p[2].x-p[0].x,p[2].y-p[0].y,p[2].z-p[0].z};
			Vec3 n{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};const float length=std::hypot(n.x,n.y,n.z);
			if(!admitted){for(unsigned i=0;i<corners;++i)if(!IsFinite(p[i]))valid=false;if(!std::isfinite(length) || length==0)valid=false;return;}
			n={n.x/length,n.y/length,n.z/length};
			for(unsigned i=2;i<corners;++i)for(const unsigned index:{0u,i-1,i})append(p[index],n,colour);
		};
		// A tapered cap, spire or tent: four slanted faces from a rectangle up to a smaller top, or to an apex at shrink one.
		const auto taper=[&](float x0,float z0,float x1,float z1,float y0,float y1,float shrink,unsigned colour){
			const float cx=(x0+x1)/2,cz=(z0+z1)/2,k=std::clamp(shrink,-1.f,1.f); // A negative shrink widens upward, for a belly.
			const float a0=cx+(x0-cx)*(1-k),a1=cx+(x1-cx)*(1-k),b0=cz+(z0-cz)*(1-k),b1=cz+(z1-cz)*(1-k);
			// A taper is a closed solid: the base is capped, so the model keeps a real underside.
			panel(4,{{{x0,y0,z0},{x1,y0,z0},{x1,y0,z1},{x0,y0,z1}}},colour);
			if(k>=1){
				panel(3,{{{x1,y0,z0},{x0,y0,z0},{cx,y1,cz}}},colour);panel(3,{{{x0,y0,z1},{x1,y0,z1},{cx,y1,cz}}},colour);
				panel(3,{{{x0,y0,z0},{x0,y0,z1},{cx,y1,cz}}},colour);panel(3,{{{x1,y0,z1},{x1,y0,z0},{cx,y1,cz}}},colour);
			}else{
				panel(4,{{{x1,y0,z0},{x0,y0,z0},{a0,y1,b0},{a1,y1,b0}}},colour);panel(4,{{{x0,y0,z1},{x1,y0,z1},{a1,y1,b1},{a0,y1,b1}}},colour);
				panel(4,{{{x0,y0,z0},{x0,y0,z1},{a0,y1,b1},{a0,y1,b0}}},colour);panel(4,{{{x1,y0,z1},{x1,y0,z0},{a1,y1,b0},{a1,y1,b1}}},colour);
				panel(4,{{{a0,y1,b0},{a0,y1,b1},{a1,y1,b1},{a1,y1,b0}}},colour);
			}
		};
		// A faceted crown or knob: a bipyramid, the cheapest solid that still reads as the reference city's trees.
		const auto gem=[&](float cx,float cy,float cz,float rx,float ry,float rz,unsigned colour){
			const std::array<std::array<float,3>,4> ring{{{cx+rx,cy,cz},{cx,cy,cz+rz},{cx-rx,cy,cz},{cx,cy,cz-rz}}};
			for(unsigned i=0;i<4;++i){const auto &a=ring[i],&b=ring[(i+1)%4];
				panel(3,{{{b[0],b[1],b[2]},{a[0],a[1],a[2]},{cx,cy+ry,cz}}},colour);
				panel(3,{{{a[0],a[1],a[2]},{b[0],b[1],b[2]},{cx,cy-ry,cz}}},colour);
			}
		};
		// Native ground/foundations stay opaque even when the upper house is hidden.
		for(unsigned y=s.y;y<s.y+house.length;++y)for(unsigned x=s.x;x<s.x+house.width;++x){const auto &t=*terrain(x,y);if(!t.key.IsValid() || t.key.category!=RenderObjectCategory::Tile)return {};float low=ground;for(unsigned c=0;c<4;++c)low=std::min(low,WorldTransform::TileCorner(x,y,t.base_height,t.slope,c).y);
			const TownDrawBox *part=nullptr;for(unsigned id=s.type_id;id<std::min(110u,s.type_id+4);++id){const auto &p=art.houses[id];if(p.root==s.type_id && p.part_x==x-s.x && p.part_y==y-s.y)part=&p.draws[draw];}if(!part)return {};
			const bool garden=family==TownFamily::Park || family==TownFamily::Stadium || family==TownFamily::Houses || family==TownFamily::Cottages || family==TownFamily::OldHouses;
			FacilityModel floor{t.key,x,y,{},hash.Value()};output=&floor.mesh;base=true;box((x-s.x)*32,(low-ground)*32,(y-s.y)*32,(x-s.x+1)*32,1,(y-s.y+1)*32,part->bare?25:garden?26:20);if(!valid || (admitted && !Scene::ValidateMeshDescriptor(floor.mesh)))return {};if(admitted)models.push_back(std::move(floor));
		}
		output=&mesh;base=false;boxes=0;
		if(s.construction_state<2){
			box(3,1,3,w-3,2,d-3,25);const float top=s.construction_state==0?std::min(h,5.f):h-1;
			for(float x:{4.f,w-6})for(float z:{4.f,d-6})box(x,2,z,x+2,top,z+2,24);
			if(s.construction_state==0)box(9,2,8,17,3,14,0);
			else for(float y=3;y<h-1;y+=std::max(8.f,(h-4)/(budget>=150?2:1))){box(4,y,4,w-4,y+1,6,24);box(4,y,d-6,w-4,y+1,d-4,24);box(4,y,6,6,y+1,d-6,24);box(w-6,y,6,w-4,y+1,d-6,24);}
		} else if(family==TownFamily::Park){
			// Crossed paths, a bench and faceted crowns on thin trunks, the same tree the forest uses.
			box(14,1,0,18,2,d,28);box(0,1,14,w,2,18,28);
			for(const auto &t:std::array<std::array<float,3>,2>{{{7,7,std::max(7.f,h*.5f)},{24,24,std::max(9.f,h*.7f)}}}) {
				box(t[0]-1,1,t[1]-1,t[0]+1,t[2]*.45f,t[1]+1,24);gem(t[0],t[2]*.72f,t[1],t[2]*.46f,t[2]*.34f,t[2]*.46f,31);
			}
			box(3,2,d-8,10,3,d-6,24);box(3,1,d-8,4,2,d-6,24);box(9,1,d-8,10,2,d-6,24);
		} else if(family==TownFamily::Fountain){
			// A tapered basin, a slim stem and a faceted drop of water instead of stacked slabs.
			taper(4,4,w-4,d-4,1,4,.12f,28);box(7,3,7,w-7,4,d-7,27);
			const float drop=std::min(3.f,h*.2f),stem=std::max(h*.3f,h-drop*2);
			taper(w/2-3,d/2-3,w/2+3,d/2+3,std::min(4.f,stem*.6f),stem,.35f,28);gem(w/2,stem+drop,d/2,drop*1.6f,drop,drop*1.6f,27);
		} else if(family==TownFamily::Statue){
			// A stepped plinth, a tapering column and a faceted head, after the reference city's columns.
			box(w/2-9,1,d/2-9,w/2+9,h*.18f,d/2+9,28);taper(w/2-7,d/2-7,w/2+7,d/2+7,h*.18f,h*.38f,.22f,28);
			taper(w/2-5,d/2-5,w/2+5,d/2+5,h*.38f,h*.70f,.20f,30);
			box(w/2-4,h*.70f,d/2-3,w/2+4,h*.88f,d/2+3,30);const float head=std::min(2.6f,h*.10f);gem(w/2,h-head,d/2,head,head,head,30);
		} else if(family==TownFamily::Stadium){
			box(5,1,5,w-5,2,d-5,26);box(7,2,d/2-.5f,w-7,2.5f,d/2+.5f,29);const unsigned tiers=budget>=150?2:1;for(unsigned step=0;step<tiers;++step){const float inset=1+step*2,level=2+(tiers-step)*(h-2)/tiers;box(inset,1,inset,w-inset,level,inset+2,28);box(inset,1,d-inset-2,w-inset,level,d-inset,28);box(inset,1,inset+2,inset+2,level,d-inset-2,28);box(w-inset-2,1,inset+2,w-inset,level,d-inset-2,28);}for(float z:{8.f,d-10}){box(w/2-4,2,z,w/2-3,7,z+1,29);box(w/2+3,2,z,w/2+4,7,z+1,29);box(w/2-3,6,z,w/2+3,7,z+1,29);}
		} else if(family==TownFamily::Igloo || family==TownFamily::Tepees){
			// A tipi is one clean cone; an igloo is a faceted dome. Both are tapers, not stacks of slabs.
			const unsigned colour=family==TownFamily::Igloo?29:wall;
			if(family==TownFamily::Tepees){
				taper(4,4,w-4,d-4,1,h*.92f,1,colour);taper(w/2-6,d-12,w/2+6,d-2,1,h*.58f,1,colour);
				box(w/2-1,h*.55f,d/2-1,w/2+1,h,d/2+1,24);box(w/2-5,1,d-4,w/2+5,h*.30f,d-3,23);
			}else{
				// A dome, not a stack of slabs: each tier follows the circle, so the silhouette curves over.
				const unsigned tiers=budget>=100?4u:3u;const float radius=w/2-2;
				for(unsigned tier=0;tier<tiers;++tier){
					const float t0=float(tier)/tiers,t1=float(tier+1)/tiers;
					const float r0=radius*std::sqrt(std::max(0.f,1-t0*t0)),r1=radius*std::sqrt(std::max(0.f,1-t1*t1*.92f));
					taper(w/2-r0,d/2-r0,w/2+r0,d/2+r0,1+(h-1)*t0,1+(h-1)*t1,1-r1/r0,colour);
				}
				taper(w/2-6,0,w/2+6,9,1,h*.30f,.22f,colour);panel(4,{{{w/2-4,1,.4f},{w/2+4,1,.4f},{w/2+4,h*.24f,.4f},{w/2-4,h*.24f,.4f}}},23);
			}
		} else if(family==TownFamily::Teapot){
			// A bellied pot: two opposed tapers, a lid cap and a faceted knob, with spout and handle kept.
			taper(9,9,25,25,1,h*.34f,-.22f,wall);taper(6,6,28,28,h*.34f,h*.74f,.30f,wall);
			taper(10,10,24,24,h*.74f,h*.88f,.34f,roof);const float knob=std::min(3.f,h*.06f);gem(17,h-knob,17,knob,knob,knob,roof);
			box(4,h*.38f,13,9,h*.52f,19,wall);box(2,h*.50f,13,6,h*.74f,19,wall);
			box(24,h*.34f,13,29,h*.44f,21,wall);box(24,h*.64f,13,29,h*.74f,21,wall);box(28,h*.34f,13,30,h*.74f,21,wall);
		} else if(family==TownFamily::PiggyBank){
			// A rounded body made of opposed tapers, a tapering snout and faceted ears.
			const float ear=std::min(2.6f,h*.09f),body=h-ear*2;
			for(float x:{6.f,22.f})for(float z:{8.f,20.f})box(x,1,z,x+4,h*.22f,z+4,wall);
			taper(5,8,28,24,h*.20f,h*.55f,-.14f,wall);taper(3,6,30,26,h*.55f,body,.30f,wall);
			taper(27,12,32,20,h*.34f,h*.58f,.22f,23);
			gem(10,body,11,ear,ear,ear,wall);gem(10,body,21,ear,ear,ear,wall);
			panel(4,{{{12,body+.4f,14},{18,body+.4f,14},{18,body+.4f,18},{12,body+.4f,18}}},23);
		} else if(family==TownFamily::Church){
			// Nave with a real gable roof, then a bell tower beside it under a pyramid cap and a needle,
			// the shape the reference city gives a parish church. Tower and nave never share a volume.
			const float eaves=h*.40f,crest=h*.56f,bell=h*.70f,cap=h*.90f;
			const float nx0=8,nx1=w-8,nz0=11,nz1=d-2,m=(nx0+nx1)/2,a0=nx0-1.5f,a1=nx1+1.5f,b0=nz0-1.5f,b1=nz1+1.5f;
			box(nx0,1,nz0,nx1,eaves,nz1,wall);
			panel(4,{{{a0,eaves,b0},{a0,eaves,b1},{m,crest,b1},{m,crest,b0}}},roof);
			panel(4,{{{a1,eaves,b1},{a1,eaves,b0},{m,crest,b0},{m,crest,b1}}},roof);
			panel(3,{{{nx1,eaves,nz0},{nx0,eaves,nz0},{m,crest,nz0}}},wall);
			panel(3,{{{nx0,eaves,nz1},{nx1,eaves,nz1},{m,crest,nz1}}},wall);
			box(11,1,2,21,bell,11,wall);
			taper(10,1,22,12,bell,cap,1,roof);
			box(15,cap,5,17,h,7,roof);
			box(14,2,1,18,h*.26f,2,23);panel(4,{{{14,h*.46f,1.6f},{18,h*.46f,1.6f},{18,h*.60f,1.6f},{14,h*.60f,1.6f}}},21);
		} else {
			const bool cottages=family==TownFamily::TownHouses || family==TownFamily::OldHouses || family==TownFamily::Cottages || family==TownFamily::Houses;
			const bool homes=cottages || family==TownFamily::SmallFlats || family==TownFamily::Flats || family==TownFamily::Hotel;
			const bool stepped=family==TownFamily::TallOffice || family==TownFamily::LargeOffice || family==TownFamily::ModernOffice;
			const float x0=cottages?4:3,z0=cottages?6:3,x1=w-x0,z1=d-z0;
			// Low-poly presentation: plinth, flat window rhythm, eaves and a real pitched or flat roof.
			// Finished generic houses are never taller than their native draw height: the ridge sits exactly on it.
			const float rise=homes?std::clamp(h*.28f,3.f,12.f):0.f,top=homes?h-rise:h-3;
			box(x0-1,1,z0-1,x1+1,3,z1+1,28);
			box(x0,3,z0,x1,top,z1,wall);
			if(s.construction_state==3) {
				// One pane per window opening, in the same rhythm on every facade.
				const unsigned allowance=budget>=150?48u:budget>=100?24u:10u;unsigned panes=0;
				const unsigned floors=std::clamp(unsigned(std::lround((top-4)/9.f)),1u,6u);const float span=(top-4)/floors;
				for(unsigned side=0;side<4 && panes<allowance;++side) {
					const bool along_x=side<2;const float lo=along_x?x0:z0,hi=along_x?x1:z1;
					const float plane=(side%2)?(along_x?z1:x1):(along_x?z0:x0),face=plane+((side%2)?.4f:-.4f);
					const unsigned columns=std::clamp(unsigned((hi-lo)/9.f),2u,4u);
					const float wide=std::min(4.5f,(hi-lo)/(columns*1.9f)),gap=((hi-lo)-columns*wide)/(columns+1);
					for(unsigned level=0;level<floors && panes<allowance;++level)for(unsigned column=0;column<columns && panes<allowance;++column) {
						const float a=lo+gap*(column+1)+wide*column,b=a+wide,y0=4+level*span+span*.22f,y1=y0+span*.46f;++panes;
						if(along_x && side%2)panel(4,{{{a,y0,face},{b,y0,face},{b,y1,face},{a,y1,face}}},21);
						else if(along_x)panel(4,{{{b,y0,face},{a,y0,face},{a,y1,face},{b,y1,face}}},21);
						else if(side%2)panel(4,{{{face,y0,b},{face,y0,a},{face,y1,a},{face,y1,b}}},21);
						else panel(4,{{{face,y0,a},{face,y0,b},{face,y1,b},{face,y1,a}}},21);
					}
				}
			}
			box(w/2-2,1,z0-1,w/2+2,std::min(top,7.f),z0,24);
			if(glass_tower){if(budget>=150)for(float x:{x0+1,x1-2}){box(x,2,z0-1,x+1,top,z0,29);box(x,2,z1,x+1,top,z1+1,29);}box(x0+6,top,z0+6,x0+10,h,z0+10,28);}
			if(s.construction_state==3){
				// A cornice marks the wall head on every family, as the reference city does.
				box(x0-1,top-1.5f,z0-1,x1+1,top,z1+1,20);
				if(homes){
					// A chimney needs room above the ridge, so the ridge drops just enough to keep the native height.
					const bool stack=cottages && budget>=100;const float over=1.5f,ridge=h-(stack?2.f:0.f),a0=x0-over,a1=x1+over,b0=z0-over,b1=z1+over;
					// The chimney straddles the ridge, the one line where the roof surface is known, so it never floats above a steep slope.
					const bool along_x=(x1-x0)>=(z1-z0);const float m=along_x?(z0+z1)/2:(x0+x1)/2;
					if(along_x){
						panel(4,{{{a1,top,b0},{a0,top,b0},{a0,ridge,m},{a1,ridge,m}}},roof);
						panel(4,{{{a0,top,b1},{a1,top,b1},{a1,ridge,m},{a0,ridge,m}}},roof);
						panel(3,{{{x0,top,z0},{x0,top,z1},{x0,ridge,m}}},wall);
						panel(3,{{{x1,top,z1},{x1,top,z0},{x1,ridge,m}}},wall);
						panel(4,{{{a1,top-1,b0},{a0,top-1,b0},{a0,top,b0},{a1,top,b0}}},roof);
						panel(4,{{{a0,top-1,b1},{a1,top-1,b1},{a1,top,b1},{a0,top,b1}}},roof);
					}else{
						panel(4,{{{a0,top,b0},{a0,top,b1},{m,ridge,b1},{m,ridge,b0}}},roof);
						panel(4,{{{a1,top,b1},{a1,top,b0},{m,ridge,b0},{m,ridge,b1}}},roof);
						panel(3,{{{x1,top,z0},{x0,top,z0},{m,ridge,z0}}},wall);
						panel(3,{{{x0,top,z1},{x1,top,z1},{m,ridge,z1}}},wall);
						panel(4,{{{a0,top-1,b0},{a0,top-1,b1},{a0,top,b1},{a0,top,b0}}},roof);
						panel(4,{{{a1,top-1,b1},{a1,top-1,b0},{a1,top,b0},{a1,top,b1}}},roof);
					}
					if(stack){if(along_x)box(x0+4,ridge-3,m-1.5f,x0+7,h,m+1.5f,22);else box(m-1.5f,ridge-3,z0+4,m+1.5f,h,z0+7,22);}
				}else{
					box(x0-1.5f,top,z0-1.5f,x1+1.5f,top+1,z1+1.5f,roof);
					box(x0+2,top+1,z0+2,x1-2,stepped?h:top+2,z1-2,roof);
				}
			}
			if(family==TownFamily::Hotel || family==TownFamily::Flats || family==TownFamily::SmallFlats)if(budget>=100 && top>9)for(float y:{top*.5f})box(x0-1,y,z0-2,x1+1,y+1,z0,20);
			if(family==TownFamily::ModernOffice){box(x0+2,3,z0-1,x0+5,top,z0,21);box(x1-5,3,z0-1,x1-2,top,z0,21);}
			if(family==TownFamily::Cinema || family==TownFamily::Theater || family==TownFamily::ShoppingMall || family==TownFamily::ShopsOffices){box(5,4,0,w-5,6,z0,roof);box(8,6,1,w-8,std::min(top,11.f),2,wall);box(7,1,z0-1,w-7,4,z0,21);}
			if(family==TownFamily::Warehouse)for(float x:{x0+2,x1-3})box(x,1,z0-1,x+1,top,z0,28);
			if(family==TownFamily::OldHouses && budget>=150)for(float x:{x0+1,x1-2})box(x,1,z0-1,x+1,top,z0,24);
		}
		if(!valid || !boxes || (admitted && !Scene::ValidateMeshDescriptor(mesh)))return {};if(admitted)models.push_back(std::move(model));
	}
	return models;
}
std::optional<std::vector<FacilityModel>> TownComponentCache::Prepare(const std::shared_ptr<const Snapshot::WorldSnapshot> &root,const GeometryView &view) {
	if(!root)return {};
	const auto frustum=ObjectFrustum::Build(view.object_view_projection,view.admission_margin);if(!frustum)return {};
	if(this->source!=root) {
		// The direct builder validates every record and recipe, even outside the view.
		auto models=BuildVoxelTowns(*root,this->appearance,view);if(!models)return {};
		std::map<Snapshot::ChunkAddress,Entry> next;
		for(const auto &[address,chunk]:*root->chunks)for(const auto &s:*chunk.structures) {
			if(!IsVoxelTown(s) || s.x/16!=address.x || s.y/16!=address.y)continue;
			const auto &house=this->appearance.houses[s.type_id];float ground=0,lowest=INFINITY,height=0;
			for(unsigned y=s.y;y<s.y+house.length;++y)for(unsigned x=s.x;x<s.x+house.width;++x) {
				const auto &tiles=*root->chunks->at({x/16,y/16}).terrain;
				const auto tile=std::ranges::find_if(tiles,[&](const auto &t){return t.x==x && t.y==y;});
				for(unsigned c=0;c<4;++c){const float h=WorldTransform::TileCorner(x,y,tile->base_height,tile->slope,c).y;ground=std::max(ground,h);lowest=std::min(lowest,h);}
			}
			for(unsigned part=s.type_id;part<std::min(110u,s.type_id+4);++part){const auto &p=this->appearance.houses[part];if(p.root==s.type_id)height=std::max(height,float(p.draws[s.orientation*4+s.construction_state].height));}
			// The same conservative whole-house bound used by the direct builder.
			const Bounds3 bounds{{float(s.x),lowest-3.f/32,float(s.y)},{float(s.x+house.width),ground+std::max(height,15.f)/32,float(s.y+house.length)}};
			const auto [at,added]=next.try_emplace(address,Entry{bounds,uint8_t(1u<<view.Lod(s.x,s.y))});
			if(!added){auto &b=at->second.bounds;b.min={std::min(b.min.x,bounds.min.x),std::min(b.min.y,bounds.min.y),std::min(b.min.z,bounds.min.z)};b.max={std::max(b.max.x,bounds.max.x),std::max(b.max.y,bounds.max.y),std::max(b.max.z,bounds.max.z)};}
		}
		this->entries=std::move(next);this->source=root;return models;
	}
	std::vector<Snapshot::ChunkAddress> selected;
	for(const auto &[address,entry]:this->entries)if(frustum->Intersects(entry.bounds) || !(entry.validated_lods&(1u<<view.Lod(address.x*16,address.y*16))))selected.push_back(address);
	// Neighbouring terrain remains available for roots whose footprint crosses a chunk.
	// Only selected owners contribute structures; the authoritative snapshot stays whole.
	auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>();
	const auto empty=std::make_shared<const std::vector<Snapshot::StructureRecord>>();
	for(const auto address:selected)for(unsigned y=address.y;y<=address.y+1;++y)for(unsigned x=address.x;x<=address.x+1;++x) {
		const Snapshot::ChunkAddress neighbour{x,y};const auto at=root->chunks->find(neighbour);if(at==root->chunks->end())continue;
		auto domains=at->second;domains.structures=empty;chunks->try_emplace(neighbour,std::move(domains));
	}
	for(const auto address:selected)chunks->at(address).structures=root->chunks->at(address).structures;
	auto part=*root;part.chunks=std::move(chunks);auto models=BuildVoxelTowns(part,this->appearance,view);if(!models)return {};
	for(const auto address:selected)this->entries.at(address).validated_lods|=uint8_t(1u<<view.Lod(address.x*16,address.y*16));
	return models;
}
}
