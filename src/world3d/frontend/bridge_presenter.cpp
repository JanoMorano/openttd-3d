/* OpenTTD-3D, GNU GPL version 2. */
#include "bridge_presenter.h"
#include "../coordinate.h"
#include "../../3rdparty/nlohmann/json.hpp"
#include "../landscape/terrain_mesher.h"
namespace World3D::Frontend {
namespace {
using Colour=std::array<uint8_t,4>;
Colour Linear(Colour c)
{
	for(unsigned i=0;i<3;++i){const float v=c[i]/255.f;c[i]=uint8_t(std::lround(255*(v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f))));}return c;
}
void Triangle(Landscape::TerrainMesh &out,Landscape::TerrainFace face,Vec3 a,Vec3 b,Vec3 c,Colour colour)
{
	const Vec3 u{b.x-a.x,b.y-a.y,b.z-a.z},v{c.x-a.x,c.y-a.y,c.z-a.z};const auto n=Landscape::PackTerrainNormal({u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x});if(!n)return;
	out.faces.push_back(face);for(const auto p:{a,b,c}){Landscape::TerrainVertex t;t.position=p;t.normal=*n;t.uv={p.x,p.z};t.tint=colour;out.indices.push_back(uint32_t(out.vertices.size()));out.vertices.push_back(t);}
}
/** Closed longitudinal prism, with independently sloped bottom/top ends. */
void Prism(Landscape::TerrainMesh &out,const Snapshot::TerrainRecord &tile,bool axis,bool reverse,float s0,float s1,float q0,float q1,float low0,float low1,float high0,float high1,Colour colour)
{
	const auto point=[&](float s,float q,float h){if(reverse)s=1-s;return axis?Vec3{tile.x+q,h,tile.y+s}:Vec3{tile.x+s,h,tile.y+q};};
	const std::array<Vec3,8> p{point(s0,q0,low0),point(s0,q1,low0),point(s1,q1,low1),point(s1,q0,low1),point(s0,q0,high0),point(s0,q1,high0),point(s1,q1,high1),point(s1,q0,high1)};
	std::array<std::array<unsigned,4>,6> sides{{{4,5,6,7},{3,2,1,0},{0,1,5,4},{1,2,6,5},{2,3,7,6},{3,0,4,7}}};
	for(unsigned i=0;i<sides.size();++i){auto f=sides[i];if(axis!=reverse)std::reverse(f.begin(),f.end());const Landscape::TerrainFace owner{tile.key,tile.x,tile.y,i!=0};Triangle(out,owner,p[f[0]],p[f[1]],p[f[2]],colour);Triangle(out,owner,p[f[0]],p[f[2]],p[f[3]],colour);}
}
}
Backend::Result<BridgeAppearance> ReadBridgeAppearance(std::string_view bytes)
{
	try {
		const auto require=[](bool v){if(!v)throw std::invalid_argument("invalid base bridge appearance");};require(bytes.size()<=65536);const auto j=nlohmann::json::parse(bytes);
		require(j.is_object() && j.size()==8 && j.at("schema_version")==1 && j.at("kind")=="voxel-base-bridges" && j.at("tile_size")==1 && j.at("height_step")==World3D::Coordinate::HEIGHT_SCALE && j.at("voxel_size")==.03125);
		const auto &forms=j.at("forms"),&colours=j.at("colours");require(forms.is_array() && forms.size()==13 && colours.is_array() && colours.size()==13);BridgeAppearance art;
		for(unsigned type=0;type<13;++type){require(forms[type].is_number_unsigned() && forms[type]<=6);art.forms[type]=BridgeForm(forms[type].get<uint8_t>());require(colours[type].is_array() && colours[type].size()==3);
			for(unsigned shade=0;shade<3;++shade){const auto &c=colours[type][shade];require(c.is_array() && c.size()==4);for(const auto &v:c)require(v.is_number_integer() && v>=0 && v<=255);require(c[3]==255);art.colours[type][shade]=c.get<Colour>();}}
		return art;
	}catch(const std::exception &e){return Backend::Error(Backend::ErrorCategory::InvalidData,e.what());}
}
std::optional<Landscape::TerrainMesh> BuildVoxelStructures(const Landscape::LandscapeChunkInput &input,const BridgeAppearance &art,const RoadAppearance &roads,const RailAppearance &rails)
{
	Landscape::TerrainMesh out;
	for(const auto &tile:input.Terrain())if(tile.x/16==input.Key().x && tile.y/16==input.Key().y) {
		const auto f=std::ranges::find(input.Foundations(),tile.key,&Snapshot::InfrastructureRecord::key);if(f==input.Foundations().end())return {};
		for(const auto *route:{&f->portal,&f->overhead}) {
			if(route->start==UINT32_MAX)continue;const auto &r=*route;const bool head=route==&f->portal;
			const auto first_face=out.faces.size();
			if(r.start>=uint64_t(input.Width())*input.Height() || r.end>=uint64_t(input.Width())*input.Height() || r.start==r.end || r.transport>1 || (r.transport==0 && r.rail_type>3) || (!r.tunnel && r.type>=13))return {};
			const auto sx=r.start%input.Width(),sy=r.start/input.Width(),ex=r.end%input.Width(),ey=r.end/input.Width();if(sx!=ex && sy!=ey)return {};
			const bool axis=sx==ex,reverse=axis?ey<sy:ex<sx;const float deck=r.height*World3D::Coordinate::HEIGHT_SCALE;
			const float extent=r.tunnel && r.start<r.end?float((axis?ey-sy:ex-sx)+1):1;
			const float h0=head && !r.tunnel && !r.flat_ramp?deck-World3D::Coordinate::HEIGHT_SCALE:deck,h1=deck;
			const auto colour=[&](unsigned i){return Linear(art.colours[r.tunnel?1:r.type][i]);};
			const auto box=[&](float a,float b,float q0,float q1,float low,float high,Colour c){Prism(out,tile,axis,head && reverse,a,b,q0,q1,h0+(h1-h0)*a+low,h0+(h1-h0)*b+low,h0+(h1-h0)*a+high,h0+(h1-h0)*b+high,c);};
			box(0,extent,.0625f,.9375f,-.0625f,0,colour(0));
			// Shared native road/tram and four rail profiles; no sprite at any angle.
			if(r.transport==1) {
				if(r.road_type!=63){box(0,extent,.25f,.75f,0,.0625f,Linear(roads.colours[0]));for(float q:{.125f,.75f})box(0,extent,q,q+.125f,0,.125f,Linear(roads.colours[1]));}
				if(r.tram_type!=63){box(0,extent,.25f,.75f,0,.046875f,Linear(roads.details[1]));for(float q:{.25f,.625f})box(0,extent,q,q+.125f,0,.109375f,Linear(roads.details[0]));}
			} else for(unsigned strip=0;strip<32;++strip) {
				const float q=(strip+.5f)/32,d=std::abs(q-.5f);if(d>7.f/32)continue;float height=.125f;unsigned shade=0;
				if(r.rail_type<2){if(d>=2.f/32 && d<=3.f/32){height=.171875f;shade=2;}}
				else if(r.rail_type==2){height=d<=2.f/32?.25f:.0625f;shade=d<=2.f/32?2:0;}
				else{height=d>=5.f/32?.1875f:.125f;shade=d>=5.f/32?1:2;}
				box(0,extent,strip/32.f,(strip+1)/32.f,0,height,Linear(rails.colours[r.rail_type][shade]));
				if(r.rail_type<2 && shade==0)for(unsigned tie=0;tie<4;++tie)box((tie*8+3)/32.f,(tie*8+4)/32.f,strip/32.f,(strip+1)/32.f,.125f,.140625f,Linear(rails.colours[r.rail_type][1]));
			}
			if(r.rail_type==1 || r.tram_type!=63){box(0,1,.484375f,.515625f,.75f,.78125f,colour(1));box(.84375f,.875f,.09375f,.125f,0,.875f,colour(1));box(.84375f,.875f,.09375f,.515625f,.75f,.78125f,colour(1));}
			if(r.tunnel) {
				for(float q:{.0625f,.8125f})box(0,1,q,q+.125f,0,.875f,colour(0));box(0,1,.0625f,.9375f,.75f,.875f,colour(0));
				for(size_t i=first_face;i<out.faces.size();++i){out.faces[i].role=Landscape::SurfaceRole::Tunnel;out.faces[i].owner.authoritative_id=std::min(r.start,r.end);}
				continue;
			}
			for(float q:{.0625f,.90625f})box(0,1,q,q+.03125f,0,.25f,colour(2));
			if(!head) {
				const auto form=art.forms[r.type];
				// Where this tile sits inside the whole span, so a suspension cable can follow the real bridge
				// instead of repeating the same crossing on every tile.
				const auto lowest=axis?std::min(sy,ey):std::min(sx,ex),highest=axis?std::max(sy,ey):std::max(sx,ex);
				const float total=float(highest-lowest),here=float((axis?tile.y:tile.x)-lowest);
				const auto along=[&](float fraction){return total>0?(here+fraction)/total:.5f;};
				const auto cable=[&](float u){return 1.25f-.95f*4*u*(1-u);};
				for(float q:{.0625f,.90625f}) {
					const float qq=q+.03125f;
					// A sloped member: the two ends carry their own heights, so a diagonal is a real diagonal.
					const auto chord=[&](float a,float b,float ya,float yb,float thick,Colour c){
						Prism(out,tile,axis,false,a,b,q,qq,deck+ya,deck+yb,deck+ya+thick,deck+yb+thick,c);
					};
					if(form==BridgeForm::Tube){box(0,1,q,qq,.25f,.875f,colour(0));for(unsigned rib=0;rib<4;++rib)box(rib*.25f,rib*.25f+.03125f,q,qq,.25f,.875f,colour(1));}
					else if(form==BridgeForm::Truss) {
						// A repeating web of two panels with a top chord and posts, the shape a steel truss actually has.
						const float high=.625f,thick=.046875f;
						box(0,1,q,qq,high-thick,high,colour(1));
						chord(0,.5f,.25f,high-thick,thick,colour(2));chord(.5f,1,high-thick,.25f,thick,colour(2));
						for(float post:{0.f,.5f})box(post,post+.046875f,q,qq,.25f,high,colour(1));
					} else if(form==BridgeForm::Cantilever) {
						// Deep over the piers and shallow at mid-tile: the cantilever profile, distinct from the truss.
						const float thick=.046875f;
						chord(0,.5f,.75f,.3125f,thick,colour(2));chord(.5f,1,.3125f,.75f,thick,colour(2));
						box(0,.046875f,q,qq,.25f,.796875f,colour(1));
					} else if(form==BridgeForm::Suspension) {
						// One parabolic cable over the whole span with vertical hangers, and a tower only at the ends.
						const float thick=.0390625f,a=cable(along(0)),m=cable(along(.5f)),b=cable(along(1));
						chord(0,.5f,a,m,thick,colour(2));chord(.5f,1,m,b,thick,colour(2));
						for(float hang:{.25f,.75f}){const float top=cable(along(hang));box(hang,hang+.015625f,q,qq,.25f,top,colour(2));}
						if(total<=0 || here<1 || here>total-1)box(0,.0625f,q,qq,0,1.3125f,colour(1));
					} else if(form==BridgeForm::Wood) {
						// A wooden trestle: bottom rail, posts and a handrail.
						box(0,1,q,qq,-.1875f,-.0625f,colour(1));
						for(float post:{0.f,.5f})box(post,post+.046875f,q,qq,-.0625f,.28125f,colour(1));
						box(0,1,q,qq,.25f,.28125f,colour(2));
					} else if(form==BridgeForm::Girder) {
						// A plate girder is one deep web with a flange along its foot.
						box(0,1,q,qq,-.28125f,-.0625f,colour(1));
						box(0,1,q-.015625f,qq+.015625f,-.3125f,-.28125f,colour(2));
					} else if(form==BridgeForm::Slab) {
						// Concrete reads as a deep edge beam with regular ribs, not as a bare deck.
						box(0,1,q,qq,-.21875f,-.0625f,colour(1));
						for(float rib:{0.f,.5f})box(rib,rib+.0625f,q-.015625f,qq+.015625f,-.265625f,-.0625f,colour(2));
					}
				}
				if(form==BridgeForm::Tube)box(0,1,.0625f,.9375f,.875f,.90625f,colour(2));
				for(unsigned corner=0;corner<4;++corner)if(r.pillars&(1<<corner)) {
					// Native corner order W,S,E,N maps to (1,0),(1,1),(0,1),(0,0).
					const float x=corner<2?.9375f:.0625f,z=corner==1 || corner==2?.9375f:.0625f;
					const auto ground=WorldTransform::TileCorner(tile.x,tile.y,tile.base_height,tile.slope,corner);const float low=ground.y;
					if(low<deck-.0625f)Prism(out,tile,axis,false,(axis?z:x)-.03125f,(axis?z:x)+.03125f,(axis?x:z)-.03125f,(axis?x:z)+.03125f,low,low,deck-.0625f,deck-.0625f,colour(0));
				}
			}
			for(size_t i=first_face;i<out.faces.size();++i){out.faces[i].role=Landscape::SurfaceRole::Bridge;out.faces[i].owner.authoritative_id=std::min(r.start,r.end);}
		}
	}
	return out;
}
std::optional<Landscape::TerrainMesh> MaskVoxelTunnelPortals(const Landscape::LandscapeChunkInput &input,const Landscape::TerrainMesh &raw)
{
	Landscape::TerrainMesh out;
	for(size_t face=0;face<raw.faces.size();++face) {
		const auto &owner=raw.faces[face];const auto f=std::ranges::find(input.Foundations(),owner.owner,&Snapshot::InfrastructureRecord::key);
		if(f==input.Foundations().end())return {};const auto &r=f->portal;
		if(r.start==UINT32_MAX || !r.tunnel){for(unsigned c=0;c<3;++c){out.indices.push_back(uint32_t(out.vertices.size()));out.vertices.push_back(raw.vertices[raw.indices[face*3+c]]);}out.faces.push_back(owner);continue;}
		const bool axis=r.start%input.Width()==r.end%input.Width();
		std::vector<Landscape::TerrainVertex> inside;for(unsigned c=0;c<3;++c)inside.push_back(raw.vertices[raw.indices[face*3+c]]);
		const auto emit=[&](const auto &polygon){for(size_t i=1;i+1<polygon.size();++i){out.faces.push_back(owner);for(auto c:{size_t(0),i,i+1}){out.indices.push_back(uint32_t(out.vertices.size()));out.vertices.push_back(polygon[c]);}}};
		// Subtract only the opening volume. Roof/terrain above it remains.
		for(unsigned plane=0;plane<4 && !inside.empty();++plane) {
			const auto distance=[&](const auto &v){const float q=axis?v.position.x-owner.x:v.position.z-owner.y;return plane==0?q-.1875f:plane==1?.8125f-q:plane==2?v.position.y-r.height*World3D::Coordinate::HEIGHT_SCALE:r.height*World3D::Coordinate::HEIGHT_SCALE+.75f-v.position.y;};
			std::vector<Landscape::TerrainVertex> next,outside;
			for(size_t i=0;i<inside.size();++i){const auto a=inside[i],b=inside[(i+1)%inside.size()];const float da=distance(a),db=distance(b);(da>=0?next:outside).push_back(a);if((da<0 && db>0) || (da>0 && db<0)){const float t=da/(da-db);auto v=a;v.position={a.position.x+t*(b.position.x-a.position.x),a.position.y+t*(b.position.y-a.position.y),a.position.z+t*(b.position.z-a.position.z)};next.push_back(v);outside.push_back(v);}}
			emit(outside);inside=std::move(next);
		}
	}return out;
}
}
