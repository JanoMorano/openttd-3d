/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "road_presenter.h"
#include "../coordinate.h"
#include "../../3rdparty/nlohmann/json.hpp"
namespace World3D::Frontend {
namespace {
void Require(bool value) { if(!value) throw std::invalid_argument("invalid M1 road appearance"); }
bool Covered(uint8_t bits,int x,int z,int width)
{
	const int lo=(8-width)/2,hi=8-lo;const bool a=x>=lo && x<hi,b=z>=lo && z<hi;
	return bits && ((a && b) || ((bits&1) && a && z<lo) || ((bits&2) && b && x>=hi) || ((bits&4) && a && z>=hi) || ((bits&8) && b && x<lo));
}
int Kind(const Snapshot::InfrastructureRecord &f,int x,int z)
{
	if(Covered(f.tram_connections,x,z,4)) {
		const auto bits=f.tram_connections;
		if(((x==2 || x==5) && (((bits&1) && z<=5) || ((bits&4) && z>=2))) ||
			((z==2 || z==5) && (((bits&8) && x<=5) || ((bits&2) && x>=2))))return 3;
	}
	return Covered(f.road_connections,x,z,4)?1:Covered(f.road_connections,x,z,6)?2:Covered(f.tram_connections,x,z,4)?4:0;
}
float Lift(int kind) {return kind==1?.0625f:kind==2?.125f:kind==3?.109375f:kind==4?.046875f:0;}
std::array<uint8_t,4> Linear(std::array<uint8_t,4> c)
{
	for(size_t i=0;i<3;++i) { const float v=c[i]/255.f;c[i]=uint8_t(std::lround(255*(v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f)))); } return c;
}
}
Backend::Result<RoadAppearance> ReadRoadAppearance(std::string_view bytes)
{
	try {
		Require(bytes.size()<=65536);std::set<std::string> keys;
		const auto j=nlohmann::json::parse(bytes,[&](int depth,nlohmann::json::parse_event_t event,nlohmann::json &v) {
			if(event==nlohmann::json::parse_event_t::key) Require(depth==1 && keys.insert(v.get<std::string>()).second);return true;
		});
		const bool extended=j.at("schema_version")==2 && j.at("kind")=="voxel-road-tram";
		Require(j.is_object() && j.size()==(extended?9:8) && j.at("schema_version").is_number_integer() && (extended || (j.at("schema_version")==1 && j.at("kind")=="m1-voxel-road")) &&
			j.at("tile_size")==1 && j.at("height_step")==World3D::Coordinate::HEIGHT_SCALE && j.at("voxel_size")==.125 && j.at("road_height")==.0625 && j.at("curb_height")==.125);
		RoadAppearance out;out.extended=extended;
		const auto read=[&](const auto &colours,auto &target) {
			Require(colours.is_array() && colours.size()==target.size());
			for(size_t i=0;i<target.size();++i) {Require(colours[i].is_array() && colours[i].size()==4);for(const auto &c:colours[i])Require(c.is_number_integer() && c>=0 && c<=255);Require(colours[i][3]==255);target[i]=colours[i].template get<std::array<uint8_t,4>>();}
		};
		read(j.at("colours"),out.colours);if(extended)read(j.at("details"),out.details);return out;
	} catch(const std::exception &e) {return Backend::Error(Backend::ErrorCategory::InvalidData,e.what());}
}
std::optional<Landscape::RoadProxy> BuildVoxelRoads(const Landscape::LandscapeChunkInput &input,const RoadAppearance &art)
{
	using namespace Landscape;struct Tile { const Snapshot::TerrainRecord *terrain;const Snapshot::InfrastructureRecord *source;float base,dx,dz;
		float Height(float x,float z) const {return this->base+this->dx*(x-this->terrain->x)+this->dz*(z-this->terrain->y);}
	};
	std::map<std::pair<int64_t,int64_t>,Tile> tiles;
	for(const auto &t:input.Roads()) {
		const auto f=std::find_if(input.Foundations().begin(),input.Foundations().end(),[&](const auto &v){return v.key==t.key;});
		if(f==input.Foundations().end()) return {};
		if(!f->road_bits && std::ranges::any_of(input.Structures(),[&](const auto &s){return s.key==t.key && s.kind==Snapshot::StructureClass::RoadDepot;})) continue;
		if(f->road_bits>15 || f->road_connections>15 || f->tram_connections>15 || f->road_disallowed>3 ||
			(f->road_connections && f->road_type==63) || (f->tram_connections && f->tram_type==63))return {};
		if(!f->road_bits) {if(art.extended)continue;return {};}
		if(!art.extended && f->road_type!=0 && f->road_type!=63)return {};
		const auto surface=BuildTerrain({&t,1},{t.x/16,t.y/16},input.Width(),input.Height(),{&*f,1});
		if(!surface || surface->indices.empty()) return {};
		const auto top=std::ranges::find_if(surface->faces,[](const auto &face){return !face.wall;});
		if(top==surface->faces.end()) return {};
		const size_t face=size_t(top-surface->faces.begin());
		const auto p=surface->vertices[surface->indices[face*3]].position,q=surface->vertices[surface->indices[face*3+1]].position,r=surface->vertices[surface->indices[face*3+2]].position;
		const Vec3 a{q.x-p.x,q.y-p.y,q.z-p.z},b{r.x-p.x,r.y-p.y,r.z-p.z},n{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
		if(n.y<=0) return {};
		const auto height=[&](float x,float z){return p.y-(n.x*(x-p.x)+n.z*(z-p.z))/n.y;};
		for(size_t i=0;i<surface->faces.size();++i) if(!surface->faces[i].wall) for(unsigned c=0;c<3;++c) {
			const auto v=surface->vertices[surface->indices[i*3+c]].position;
			if(std::abs(height(v.x,v.z)-v.y)>1e-5f) return {};
		}
		tiles.emplace(std::pair{int64_t(t.x),int64_t(t.y)},Tile{&t,&*f,height(t.x,t.y),-n.x/n.y,-n.z/n.y});
	}
	const auto height=[&](int64_t x,int64_t z,float wx,float wz) {
		if(x<0 || z<0) return -INFINITY;const auto at=tiles.find({x/8,z/8});if(at==tiles.end())return -INFINITY;
		const auto &tile=at->second;const int kind=Kind(*tile.source,int(x%8),int(z%8));
		return kind?tile.Height(wx,wz)+Lift(kind):-INFINITY;
	};
	RoadProxy out;
	const auto quad=[&](const Snapshot::TerrainRecord &t,std::array<Vec3,4> p,bool wall,std::array<uint8_t,4> colour) {
		const Vec3 a{p[1].x-p[0].x,p[1].y-p[0].y,p[1].z-p[0].z},b{p[2].x-p[0].x,p[2].y-p[0].y,p[2].z-p[0].z};
		const auto normal=PackTerrainNormal({a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x});if(!normal)throw std::logic_error("degenerate road cell");
		for(const auto tri:{std::array<uint8_t,3>{0,1,2},std::array<uint8_t,3>{0,2,3}}) {out.mesh.faces.push_back({t.key,t.x,t.y,wall});for(auto c:tri) {TerrainVertex v;v.position=p[c];v.normal=*normal;v.uv={p[c].x,p[c].z};v.tint=Linear(colour);out.mesh.indices.push_back(uint32_t(out.mesh.vertices.size()));out.mesh.vertices.push_back(v);}}
	};
	for(const auto &[position,tile]:tiles) {
		(void)position;const auto &t=*tile.terrain;if(t.x/16!=input.Key().x || t.y/16!=input.Key().y)continue;
		for(int z=0;z<8;++z)for(int x=0;x<8;++x) {
			const int kind=Kind(*tile.source,x,z);if(!kind)continue;const int64_t gx=int64_t(t.x)*8+x,gz=int64_t(t.y)*8+z;
			const float x0=t.x+x*.125f,x1=x0+.125f,z0=t.y+z*.125f,z1=z0+.125f,lift=Lift(kind);
			std::array<Vec3,4> top{{{x0,0,z0},{x0,0,z1},{x1,0,z1},{x1,0,z0}}},bottom=top;
			for(size_t i=0;i<4;++i) {bottom[i].y=tile.Height(top[i].x,top[i].z);top[i].y=bottom[i].y+lift;}
			const auto colour=kind==3?art.details[0]:art.colours[kind==1?0:kind==2?1:2];
			quad(t,top,false,colour);quad(t,{bottom[3],bottom[2],bottom[1],bottom[0]},true,art.colours[2]);
			const std::array<std::pair<int64_t,int64_t>,4> neighbours{{{gx-1,gz},{gx,gz+1},{gx+1,gz},{gx,gz-1}}};
			for(size_t edge=0;edge<4;++edge) {
				const auto a=edge,b=(edge+1)%4;const auto [nx,nz]=neighbours[edge];
				auto lo=bottom[a],hi=bottom[b];lo.y=std::max(lo.y,height(nx,nz,lo.x,lo.z));hi.y=std::max(hi.y,height(nx,nz,hi.x,hi.z));
				if(lo.y<top[a].y-1e-6f && hi.y<top[b].y-1e-6f)quad(t,{hi,top[b],top[a],lo},true,art.colours[2]);
			}
		}
		const auto box=[&](float x0,float z0,float x1,float z1,float low,float high,std::array<uint8_t,4> colour) {
			x0+=t.x;x1+=t.x;z0+=t.y;z1+=t.y;
			std::array<Vec3,4> top{{{x0,0,z0},{x0,0,z1},{x1,0,z1},{x1,0,z0}}},bottom=top;
			for(size_t i=0;i<4;++i) {bottom[i].y=tile.Height(top[i].x,top[i].z)+low;top[i].y=tile.Height(top[i].x,top[i].z)+high;}
			quad(t,top,false,colour);quad(t,{bottom[3],bottom[2],bottom[1],bottom[0]},true,colour);
			for(size_t a=0;a<4;++a) {const auto b=(a+1)%4;quad(t,{bottom[b],top[b],top[a],bottom[a]},true,colour);}
		};
		if(tile.source->tram_connections) {
			box(.8125f,.8125f,.875f,.875f,0,.75f,art.details[1]);
			box(.46875f,.8125f,.875f,.84375f,.71875f,.75f,art.details[1]);
			const auto bits=tile.source->tram_connections;
			if(bits&5)box(.46875f,bits&1?0:.46875f,.5f,bits&4?1:.5f,.6875f,.71875f,art.details[1]);
			if(bits&10)box(bits&8?0:.46875f,.46875f,bits&2?1:.5f,.5f,.6875f,.71875f,art.details[1]);
		}
		if(tile.source->roadworks)for(float x:{.3125f,.625f})box(x,.4375f,x+.0625f,.5f,.0625f,.25f,art.details[2]);
		if(tile.source->road_disallowed && tile.source->road_connections) {
			const bool x=tile.source->road_connections==10;const bool reverse=(tile.source->road_disallowed==2)!=!x;
			for(int step=0;step<3;++step) {
				const float along=.3125f+step*.125f,across=.4375f;
				box(x?along:across,x?across:along,x?along+.0625f:across+.125f,x?across+.125f:along+.0625f,.0625f,.078125f,art.details[tile.source->road_disallowed==3?4:3]);
			}
			const float head=reverse?.25f:.6875f;
			box(x?head:.3125f,x?.3125f:head,x?head+.0625f:.6875f,x?.6875f:head+.0625f,.0625f,.078125f,art.details[3]);
		}
	}
	if(art.extended && !AppendVoxelCrossings(input,art,out.mesh))return {};
	return out;
}
}
