/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file catalog_infrastructure.cpp Placement of catalog infrastructure in one map chunk. */
#include "catalog_infrastructure.h"
#include "../../3rdparty/fmt/format.h"
#include "../coordinate.h"
#include <algorithm>
#include <cmath>
namespace World3D::Frontend {
std::optional<TileSurface> TileSurface::Of(const Snapshot::TerrainRecord &tile,const Snapshot::InfrastructureRecord *foundation,uint32_t width,uint32_t height) {
	TileSurface out;out.x=float(tile.x);out.y=float(tile.y);out.base=WorldTransform::TileCorner(tile.x,tile.y,tile.base_height,0,0).y;
	auto mesh=Landscape::BuildTerrain({&tile,1},{tile.x/16,tile.y/16},width,height,foundation?std::span(foundation,1):std::span<const Snapshot::InfrastructureRecord>{});if(!mesh)return {};
	bool first=true;
	for(size_t face=0;face<mesh->faces.size();++face)if(!mesh->faces[face].wall)for(unsigned c=0;c<3;++c) {
		const float y=mesh->vertices[mesh->indices[face*3+c]].position.y;
		if(first){out.base=y;first=false;}else if(y!=out.base)out.flat=false;
	}
	if(!out.flat)out.mesh=std::move(*mesh);
	return out;
}
float TileSurface::Height(float px,float pz) const {
	if(this->flat)return this->base;
	px=std::clamp(px,0.f,1.f)+this->x;pz=std::clamp(pz,0.f,1.f)+this->y;
	float best=this->base,distance=INFINITY;
	for(size_t face=0;face<this->mesh.faces.size();++face)if(!this->mesh.faces[face].wall) {
		const auto corner=[&](unsigned c){return this->mesh.vertices[this->mesh.indices[face*3+c]].position;};const auto a=corner(0),b=corner(1),c=corner(2);
		const float d=(b.z-c.z)*(a.x-c.x)+(c.x-b.x)*(a.z-c.z);if(!d)continue;
		const float u=((b.z-c.z)*(px-c.x)+(c.x-b.x)*(pz-c.z))/d,v=((c.z-a.z)*(px-c.x)+(a.x-c.x)*(pz-c.z))/d,outside=-std::min({u,v,1-u-v,0.f});
		if(outside<distance){distance=outside;best=u*a.y+v*b.y+(1-u-v)*c.y;}
	}
	return best;
}
namespace {
using Colour=std::array<uint8_t,4>;
constexpr Colour WHITE{255,255,255,255};
/** Transform must be a rotation or a shear: it keeps the winding. */
template <typename F> void Emit(Landscape::TerrainMesh &out,const Content::CatalogMesh &mesh,Landscape::TerrainFace face,F &&place) {
	if(mesh.Empty())return;
	std::vector<uint32_t> local(mesh.vertices.size(),UINT32_MAX);
	for(const auto index:mesh.indices) {
		if(local[index]==UINT32_MAX) {
			local[index]=uint32_t(out.vertices.size());
			Landscape::TerrainVertex v;v.position=place(mesh.vertices[index].position);v.uv=mesh.vertices[index].uv;v.tint=WHITE;out.vertices.push_back(v);
		}
		out.indices.push_back(local[index]);
	}
	out.faces.insert(out.faces.end(),mesh.indices.size()/3,face);
}
/** Plain box for the few things the catalog has no model of: wires, road works and one-way arrows. Its sides are darker, like in the pictures. */
template <typename F> void Box(Landscape::TerrainMesh &out,std::array<float,2> white,Landscape::TerrainFace face,Vec3 a,Vec3 b,Colour colour,F &&place) {
	const std::array<Vec3,8> p{{{a.x,a.y,a.z},{a.x,a.y,b.z},{b.x,a.y,b.z},{b.x,a.y,a.z},{a.x,b.y,a.z},{a.x,b.y,b.z},{b.x,b.y,b.z},{b.x,b.y,a.z}}};
	constexpr unsigned sides[6][4]{{4,5,6,7},{3,2,1,0},{0,1,5,4},{1,2,6,5},{2,3,7,6},{3,0,4,7}};constexpr float light[6]{1,.4f,.6f,.8f,.6f,.8f};
	for(unsigned side=0;side<6;++side) {
		const auto first=uint32_t(out.vertices.size());
		for(const auto corner:sides[side]){Landscape::TerrainVertex v;v.position=place(p[corner]);v.uv=white;for(unsigned c=0;c<3;++c)v.tint[c]=uint8_t(colour[c]*light[side]);out.vertices.push_back(v);}
		for(const auto i:{0u,1u,2u,0u,2u,3u})out.indices.push_back(first+i);
		out.faces.insert(out.faces.end(),2,face);
	}
}
const Snapshot::InfrastructureRecord *Record(const Landscape::LandscapeChunkInput &input,RenderObjectKey key) {
	const auto at=std::ranges::find(input.Foundations(),key,&Snapshot::InfrastructureRecord::key);return at==input.Foundations().end()?nullptr:&*at;
}
/** Catalog bridges start at x=0 and run along +x; the other axis is a quarter turn, not a mirror image. */
Vec3 Turn(const Snapshot::TerrainRecord &tile,bool axis,Vec3 p) {return axis?Vec3{tile.x+1-p.z,p.y,tile.y+p.x}:Vec3{tile.x+p.x,p.y,tile.y+p.z};}
constexpr Colour WIRE{34,34,38,255},STAKE{190,86,8,255},ARROW{205,190,120,255},NO_ENTRY{150,10,6,255};
/** Tram tracks are made for the lane of a town road. Bare roads, pavements and level crossings are higher and would hide them. */
constexpr float TRAM_LIFT=.005f,PAVEMENT_LIFT=.021f;
constexpr std::array<float,4> CROSSING_LIFT{.026f,.026f,.04f,.04f};
}
std::optional<Landscape::RoadProxy> BuildCatalogInfrastructure(const Landscape::LandscapeChunkInput &input,const Content::CatalogPack &pack) {
	using Snapshot::TileClass;
	Landscape::RoadProxy out;auto &mesh=out.mesh;
	for(const auto &tile:input.Terrain())if(tile.x/16==input.Key().x && tile.y/16==input.Key().y) {
		const auto *f=Record(input,tile.key);if(!f)return {};
		if(tile.fence_styles) {
			// Style by edge in the order NE, SE, SW, NW; the catalog shows the south-western and the south-eastern one.
			const auto ground=TileSurface::Of(tile,f,input.Width(),input.Height());if(!ground)return {};
			for(unsigned edge=0;edge<4;++edge)if(const unsigned style=(tile.fence_styles>>(3*edge))&7) {
				const auto *model=pack.State(fmt::format("scenery-fence_sprites-{}/{}",style-1,edge==0 || edge==2?0:1));if(!model)continue; // The seventh style is empty.
				constexpr float ACROSS=15.f/16;
				Emit(mesh,model->body,{tile.key,tile.x,tile.y,false},[&](Vec3 p){if(edge==0)p.x-=ACROSS;if(edge==3)p.z-=ACROSS;return Vec3{tile.x+p.x,p.y+ground->Height(p.x,p.z),tile.y+p.z};});
			}
		}
		const bool road=tile.tile_class==TileClass::Road,rail=tile.tile_class==TileClass::Railway,station=tile.tile_class==TileClass::Station,portal=f->portal.start!=UINT32_MAX;
		if(!portal && f->overhead.start==UINT32_MAX && !((road || rail || station) && (f->road_bits || f->rail_bits || f->tram_connections)))continue;
		if(f->rail_bits>63 || f->road_connections>15 || f->tram_connections>15)return {};
		const auto surface=TileSurface::Of(tile,portal?nullptr:f,input.Width(),input.Height());if(!surface)return {};
		const auto draped=[&](Vec3 p){return Vec3{tile.x+p.x,p.y+surface->Height(p.x,p.z),tile.y+p.z};};
		const Landscape::TerrainFace face{tile.key,tile.x,tile.y,false};
		const auto lay=[&](const std::string &state,float lift=0){const auto *model=pack.State(state);if(model)Emit(mesh,model->body,face,[&](Vec3 p){p.y+=lift;return draped(p);});return model!=nullptr;};
		const auto trams=[&](const std::string &state,float lift){if(const auto *model=pack.State(state))Emit(mesh,model->body,face,[&](Vec3 p){p.y=TramHeight(p.y)+lift;return draped(p);});};
		const bool paved=f->roadside>=2 && f->roadside!=6,white=f->snow_or_desert;
		if((road || rail || station) && !portal) {
			const bool crossing=road && f->rail_bits,known_rail=f->rail_type<4,known_road=f->road_type==0 || f->road_type==63;
			if((f->rail_bits && !known_rail) || (road && !known_road))out.unsupported.push_back({tile.key,f->road_type,f->tram_type,f->rail_bits});
			if(crossing && known_rail) {
				const auto device=std::ranges::find(input.Devices(),tile.key,&Snapshot::DeviceRecord::key);const bool barred=device!=input.Devices().end() && device->crossing_barred;
				lay(fmt::format("crossing-{}-{}/{}",f->rail_type,f->road_bits==10?1:0,barred?1:0));
				if(f->tram_connections && f->tram_type!=63)trams(fmt::format("road-1-{}/2",f->tram_connections),CROSSING_LIFT[f->rail_type]);
			} else {
				if(f->rail_bits && known_rail)lay(fmt::format("rail-{}-{}/0",f->rail_type,f->rail_bits));
				// Pavements where the town laid them, bare edges in the country, on snow and in the desert.
				if(road && f->road_connections)lay(fmt::format("road-0-{}/{}",f->road_connections,paved?1:white?2:0));
				if(f->tram_connections && f->tram_type!=63 && (road || station))trams(fmt::format("road-1-{}/{}",f->tram_connections,f->road_connections || station?2:white?1:0),station || (f->road_connections && !paved)?TRAM_LIFT:f->tram_connections&~f->road_connections && f->road_connections?PAVEMENT_LIFT:0);
			}
			const auto box=[&](float x0,float z0,float x1,float z1,float low,float high,Colour colour){Box(mesh,pack.white,face,{x0,low,z0},{x1,high,z1},colour,draped);};
			if(f->rail_bits && f->rail_type==1) {
				constexpr std::array<std::array<float,4>,6> ends{{{0,.5f,1,.5f},{.5f,0,.5f,1},{.5f,0,0,.5f},{1,.5f,.5f,1},{1,.5f,.5f,0},{.5f,1,0,.5f}}};
				for(unsigned track=0;track<6;++track)if(f->rail_bits&(1<<track)) {
					const auto [x0,z0,x1,z1]=ends[track];const float dx=x1-x0,dz=z1-z0,l=std::hypot(dx,dz);
					// The box lies along x and is turned onto the track.
					const auto along=[&](Vec3 p){const float s=p.x,q=p.z;return draped({x0+dx*s-dz/l*q,p.y,z0+dz*s+dx/l*q});};
					Box(mesh,pack.white,face,{0,WIRE_HEIGHT,-.006f},{1,WIRE_HEIGHT+.012f,.006f},WIRE,along);
					if((tile.x+tile.y)%2==0 || track>1) {
						const float s=.5f,w=.014f/l;
						Box(mesh,pack.white,face,{s-w,0,.29f},{s+w,WIRE_HEIGHT+.09f,.318f},WIRE,along);
						Box(mesh,pack.white,face,{s-w*.6f,WIRE_HEIGHT+.05f,-.02f},{s+w*.6f,WIRE_HEIGHT+.07f,.29f},WIRE,along);
						Box(mesh,pack.white,face,{s-w*.4f,WIRE_HEIGHT+.012f,-.005f},{s+w*.4f,WIRE_HEIGHT+.05f,.005f},WIRE,along);
					}
				}
			}
			if(road && f->roadworks)for(float x:{.3125f,.625f}){box(x,.4375f,x+.0625f,.5f,.016f,.16f,STAKE);box(x-.02f,.4175f,x+.0825f,.52f,.016f,.03f,STAKE);}
			if(road && f->road_disallowed && f->road_connections && !crossing) {
				const bool x=f->road_connections==10,reverse=(f->road_disallowed==2)!=!x;const auto colour=f->road_disallowed==3?NO_ENTRY:ARROW;
				for(int step=0;step<3;++step){const float a=.3125f+step*.125f;box(x?a:.46875f,x?.46875f:a,x?a+.0625f:.53125f,x?.53125f:a+.0625f,.018f,.021f,colour);}
				const float head=reverse?.25f:.6875f;box(x?head:.375f,x?.375f:head,x?head+.0625f:.625f,x?.625f:head+.0625f,.018f,.021f,colour);
			}
		}
		for(const auto *route:{&f->portal,&f->overhead}) {
			if(route->start==UINT32_MAX)continue;const auto &r=*route;const bool head=route==&f->portal;
			const uint64_t tiles=uint64_t(input.Width())*input.Height();
			if(r.start>=tiles || r.end>=tiles || r.start==r.end || r.transport>2 || (r.transport<2 && !r.tunnel && r.type>=13))return {};
			const uint32_t sx=r.start%input.Width(),sy=r.start/input.Width(),ex=r.end%input.Width(),ey=r.end/input.Width();if(sx!=ex && sy!=ey)return {};
			auto owner=face;owner.role=r.tunnel?Landscape::SurfaceRole::Tunnel:Landscape::SurfaceRole::Bridge;owner.owner.authoritative_id=std::min(r.start,r.end);
			const float deck=r.height*Coordinate::HEIGHT_SCALE;
			if((r.transport==0 && r.rail_type>3) || (r.transport==1 && r.road_type!=0 && r.road_type!=63))out.unsupported.push_back({tile.key,r.road_type,r.tram_type,f->rail_bits});
			if(r.transport==2) {
				// Four heads named after the side the channel runs to; ships sail at the height of the deck.
				constexpr std::array<unsigned,4> heads{3,2,1,4};constexpr float WATER=.884f;if(r.tunnel || r.direction>3)return {};
				const auto *model=pack.State(fmt::format("aqueduct/{}",head?heads[r.direction]:0));if(!model)return {};
				Emit(mesh,model->body,owner,[&](Vec3 p){
					auto at=head?Vec3{tile.x+p.x,p.y,tile.y+p.z}:Turn(tile,sx==ex,p);
					at.y=!head && p.y<.5f?surface->Height(at.x-tile.x,at.z-tile.y):deck+p.y-WATER; // Pillars reach the ground.
					return at;
				});
				continue;
			}
			if(r.tunnel) {
				const unsigned family=r.transport==0?std::min<unsigned>(r.rail_type,3):r.road_type!=63?4:5;
				const auto *model=pack.State(fmt::format("tunnel-{}/{}",family,r.direction));if(!model)return {};
				Emit(mesh,model->body,owner,[&](Vec3 p){return Vec3{tile.x+p.x,deck+p.y,tile.y+p.z};});
				continue;
			}
			const bool axis=sx==ex;const uint32_t low=axis?std::min(sy,ey):std::min(sx,ex),high=axis?std::max(sy,ey):std::max(sx,ex),here=axis?tile.y:tile.x;
			const char *name=here==low?"ramp-up":here==high?"ramp-down":here==low+1 && high-low>2?"first":here==high-1 && high-low>2?"last":"middle";
			const auto *model=pack.Model(fmt::format("bridge-{}/{}",r.type,name));if(!model)return {};
			const float drop=head && !r.flat_ramp?Coordinate::HEIGHT_SCALE:0,y0=deck-(here==low?drop:0),y1=deck-(here==high?drop:0);
			const auto on=[&](Vec3 p){p.y+=y0+(y1-y0)*p.x;return Turn(tile,axis,p);};
			Emit(mesh,model->body,owner,on);
			constexpr float LEVEL=.25f,HANGING=.05f; // The picture's bridge stands one quarter tile high; what hangs under the deck keeps its size.
			// Like the original, a bridge stands on nothing where a building below is in the way of its pillars.
			// The original keeps the pillars in the corners of a station; there they would go through its walls.
			if(head || (r.pillars && !station))Emit(mesh,model->legs,owner,[&](Vec3 p) {
				const float standing=LEVEL*(here==low?p.x:here==high?1-p.x:1),top=y0+(y1-y0)*p.x;
				const float foot=standing>HANGING+.01f?std::clamp((-p.y-HANGING)/(standing-HANGING),0.f,1.f):-p.y>standing*.5f?1.f:0.f;
				auto at=Turn(tile,axis,p);at.y=top+p.y+foot*(surface->Height(at.x-tile.x,at.z-tile.y)-top+standing);return at;
			});
			const auto carry=[&](const std::string &state,float lift=0){if(const auto *way=pack.State(state))Emit(mesh,way->body,owner,[&](Vec3 p){p.y=(state.starts_with("road-1-")?TramHeight(p.y):p.y)+lift;return on(p);});};
			if(r.transport==0)carry(fmt::format("rail-{}-1/0",std::min<unsigned>(r.rail_type,3)));
			else {if(r.road_type!=63)carry("road-0-10/2");if(r.tram_type!=63)carry("road-1-10/2",TRAM_LIFT);}
			if(r.transport==0 && r.rail_type==1) {
				Box(mesh,pack.white,owner,{0,WIRE_HEIGHT,.494f},{1,WIRE_HEIGHT+.012f,.506f},WIRE,on);
				if((tile.x+tile.y)%2==0){Box(mesh,pack.white,owner,{.486f,0,.79f},{.514f,WIRE_HEIGHT+.09f,.818f},WIRE,on);Box(mesh,pack.white,owner,{.492f,WIRE_HEIGHT+.05f,.48f},{.508f,WIRE_HEIGHT+.07f,.79f},WIRE,on);}
			}
		}
	}
	return out;
}
std::optional<Landscape::TerrainMesh> MaskCatalogTunnelPortals(const Landscape::LandscapeChunkInput &input,const Landscape::TerrainMesh &raw) {
	Landscape::TerrainMesh out;
	for(size_t face=0;face<raw.faces.size();++face) {
		const auto &owner=raw.faces[face];const auto *f=Record(input,owner.owner);if(!f)return {};const auto &r=f->portal;
		std::vector<Landscape::TerrainVertex> inside;for(unsigned c=0;c<3;++c)inside.push_back(raw.vertices[raw.indices[face*3+c]]);
		const auto emit=[&](const auto &polygon){for(size_t i=1;i+1<polygon.size();++i){out.faces.push_back(owner);for(auto c:{size_t(0),i,i+1}){out.indices.push_back(uint32_t(out.vertices.size()));out.vertices.push_back(polygon[c]);}}};
		if(r.start==UINT32_MAX || !r.tunnel){emit(inside);continue;}
		const bool axis=r.start%input.Width()==r.end%input.Width(),low=r.direction==0 || r.direction==3;
		// The opening reaches from the open edge to the dark end of the bore; the model covers it and the hill behind it stays.
		constexpr float END=.28f;
		for(unsigned plane=0;plane<3 && !inside.empty();++plane) {
			const auto distance=[&](const auto &v){const float q=axis?v.position.x-owner.x:v.position.z-owner.y;const float along=axis?v.position.z-owner.y:v.position.x-owner.x;return plane==0?q-.25f:plane==1?.75f-q:low?along-END:1-END-along;};
			std::vector<Landscape::TerrainVertex> next,outside;
			for(size_t i=0;i<inside.size();++i){const auto a=inside[i],b=inside[(i+1)%inside.size()];const float da=distance(a),db=distance(b);(da>=0?next:outside).push_back(a);if((da<0 && db>0) || (da>0 && db<0)){const float t=da/(da-db);auto v=a;v.position={a.position.x+t*(b.position.x-a.position.x),a.position.y+t*(b.position.y-a.position.y),a.position.z+t*(b.position.z-a.position.z)};next.push_back(v);outside.push_back(v);}}
			emit(outside);inside=std::move(next);
		}
	}
	return out;
}
}
