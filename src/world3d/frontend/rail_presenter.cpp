/* OpenTTD-3D, GNU GPL version 2. */
#include "rail_presenter.h"
#include "../coordinate.h"
#include "../../3rdparty/nlohmann/json.hpp"
#include "../landscape/terrain_mesher.h"
namespace World3D::Frontend {
Backend::Result<RailAppearance> ReadRailAppearance(std::string_view bytes)
{
	try {
		const auto require=[](bool v){if(!v)throw std::invalid_argument("invalid base rail appearance");};
		require(bytes.size()<=65536);const auto j=nlohmann::json::parse(bytes);
		require(j.is_object() && j.size()==7 && j.at("schema_version")==1 && j.at("kind")=="voxel-base-rail" && j.at("tile_size")==1 && j.at("height_step")==World3D::Coordinate::HEIGHT_SCALE && j.at("voxel_size")==.03125);
		RailAppearance art;const auto &families=j.at("colours");require(families.is_array() && families.size()==4);
		for(unsigned family=0;family<4;++family){require(families[family].is_array() && families[family].size()==3);
			for(unsigned colour=0;colour<3;++colour){const auto &c=families[family][colour];require(c.is_array() && c.size()==4);for(const auto &channel:c)require(channel.is_number_integer() && channel>=0 && channel<=255);require(c[3]==255);art.colours[family][colour]=c.get<RailAppearance::Colour>();}
		}return art;
	}catch(const std::exception &e){return Backend::Error(Backend::ErrorCategory::InvalidData,e.what());}
}
std::optional<Landscape::TerrainMesh> BuildVoxelRails(const Landscape::LandscapeChunkInput &input,const RailAppearance &art)
{
	using namespace Landscape;TerrainMesh out;auto colours=art.colours;
	for(auto &family:colours)for(auto &c:family)for(unsigned channel=0;channel<3;++channel){const float v=c[channel]/255.f;c[channel]=uint8_t(std::lround(255*(v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f))));}
	for(const auto &tile:input.Terrain()) {
		if(tile.tile_class!=Snapshot::TileClass::Railway || tile.x/16!=input.Key().x || tile.y/16!=input.Key().y)continue;
		const auto source=std::ranges::find(input.Foundations(),tile.key,&Snapshot::InfrastructureRecord::key);if(source==input.Foundations().end())return {};
		if(!source->rail_bits)continue; // Depots have their own later facility presenter.
		if(source->rail_bits>63 || source->rail_type>3)return {};
		const auto surface=BuildTerrain({&tile,1},input.Key(),input.Width(),input.Height(),{&*source,1});if(!surface || surface->indices.empty())return {};
		const auto triangle=[&](Vec3 a,Vec3 b,Vec3 c,bool wall,const RailAppearance::Colour &colour){
			const Vec3 ab{b.x-a.x,b.y-a.y,b.z-a.z},ac{c.x-a.x,c.y-a.y,c.z-a.z};const auto n=PackTerrainNormal({ab.y*ac.z-ab.z*ac.y,ab.z*ac.x-ab.x*ac.z,ab.x*ac.y-ab.y*ac.x});if(!n)return;
			out.faces.push_back({tile.key,tile.x,tile.y,wall});for(const auto p:{a,b,c}){TerrainVertex v;v.position=p;v.normal=*n;v.uv={p.x,p.z};v.tint=colour;out.indices.push_back(uint32_t(out.vertices.size()));out.vertices.push_back(v);}
		};
		// Clip each solid cell to each native support triangle. A halftile may
		// contain two different planes: never bridge that step with one plane.
		const auto prism=[&](float x0,float z0,float x1,float z1,float low,float high,unsigned colour){
			for(size_t face=0;face<surface->faces.size();++face)if(!surface->faces[face].wall) {
				std::array<Vec3,3> support;for(unsigned c=0;c<3;++c){support[c]=surface->vertices[surface->indices[face*3+c]].position;support[c].x-=tile.x;support[c].z-=tile.y;}
				const auto a=support[0],b=support[1],c=support[2];const Vec3 ab{b.x-a.x,b.y-a.y,b.z-a.z},ac{c.x-a.x,c.y-a.y,c.z-a.z},n{ab.y*ac.z-ab.z*ac.y,ab.z*ac.x-ab.x*ac.z,ab.x*ac.y-ab.y*ac.x};if(n.y<=0)return false;
				std::vector<Vec3> polygon{{x0,0,z0},{x0,0,z1},{x1,0,z1},{x1,0,z0}};
				for(unsigned edge=0;edge<3 && !polygon.empty();++edge) {
					const auto p=support[edge],q=support[(edge+1)%3];const auto inside=[&](Vec3 v){return (q.z-p.z)*(v.x-p.x)-(q.x-p.x)*(v.z-p.z);};std::vector<Vec3> clipped;
					for(size_t i=0;i<polygon.size();++i){const auto u=polygon[i],v=polygon[(i+1)%polygon.size()];const float du=inside(u),dv=inside(v);if(du>=0)clipped.push_back(u);if((du<0 && dv>0) || (du>0 && dv<0)){const float t=du/(du-dv);clipped.push_back({u.x+t*(v.x-u.x),0,u.z+t*(v.z-u.z)});}}
					polygon=std::move(clipped);
				}
				if(polygon.size()<3)continue;auto bottom=polygon,top=polygon;
				for(size_t i=0;i<polygon.size();++i){const auto p=polygon[i];const float y=a.y-(n.x*(p.x-a.x)+n.z*(p.z-a.z))/n.y;bottom[i]={tile.x+p.x,y+low,tile.y+p.z};top[i]={tile.x+p.x,y+high,tile.y+p.z};}
				for(size_t i=1;i+1<polygon.size();++i){triangle(top[0],top[i],top[i+1],false,colours[source->rail_type][colour]);triangle(bottom[0],bottom[i+1],bottom[i],true,colours[source->rail_type][colour]);}
				for(size_t i=0;i<polygon.size();++i){const auto j=(i+1)%polygon.size();triangle(bottom[j],top[j],top[i],true,colours[source->rail_type][colour]);triangle(bottom[j],top[i],bottom[i],true,colours[source->rail_type][colour]);}
			}
			return true;
		};
		for(unsigned z=0;z<32;++z)for(unsigned x=0;x<32;++x) {
			const float px=(x+.5f)/32,pz=(z+.5f)/32;
			const std::array<float,6> distance{pz-.5f,px-.5f,px+pz-.5f,px+pz-1.5f,px-pz-.5f,pz-px-.5f};
			float high=0;unsigned colour=0;bool wire=false;
			for(unsigned bit=0;bit<6;++bit)if(source->rail_bits&(1<<bit)) {
				const float d=std::abs(distance[bit]);if(d>7.f/32)continue;
				float lift=.125f;unsigned shade=0;
				if(source->rail_type<2){if(d>=2.f/32 && d<=3.f/32){lift=RAIL_HEAD_HEIGHT;shade=2;}else if((bit==1 || bit==4 || bit==5?z:x)%8==3){lift=.140625f;shade=1;}}
				else if(source->rail_type==2){lift=d<=2.f/32?.25f:.0625f;shade=d<=2.f/32?2:0;}
				else {lift=d>=5.f/32?.1875f:.125f;shade=d>=5.f/32?1:2;}
				if(lift>high){high=lift;colour=shade;}wire|=d<=1.f/64;
			}
			if(high && !prism(x/32.f,z/32.f,(x+1)/32.f,(z+1)/32.f,0,high,colour))return {};
			if(source->rail_type==1 && wire && !prism(x/32.f,z/32.f,(x+1)/32.f,(z+1)/32.f,.75f,.78125f,1))return {};
		}
		if(source->rail_type==1) {
			if(!prism(.84375f,.09375f,.875f,.125f,0,.875f,1))return {};
			const std::array<std::pair<float,float>,6> attachment{{{.5f,.5f},{.5f,.5f},{.25f,.25f},{.75f,.75f},{.75f,.25f},{.25f,.75f}}};
			std::set<std::pair<float,float>> links;
			for(unsigned bit=0;bit<6;++bit)if(source->rail_bits&(1<<bit))links.insert(attachment[bit]);
			for(const auto [x,z]:links)if(!prism(.84375f,.09375f,.875f,z+.015625f,.75f,.78125f,1) || !prism(x-.015625f,z-.015625f,.875f,z+.015625f,.75f,.78125f,1))return {};
		}
	}return out;
}
std::optional<Landscape::RoadProxy> BuildVoxelInfrastructure(const Landscape::LandscapeChunkInput &input,const RoadAppearance &roads,const RailAppearance &rails)
{
	auto out=BuildVoxelRoads(input,roads);const auto track=BuildVoxelRails(input,rails);if(!out || !track)return {};
	const auto offset=uint32_t(out->mesh.vertices.size());out->mesh.vertices.insert(out->mesh.vertices.end(),track->vertices.begin(),track->vertices.end());
	for(auto index:track->indices)out->mesh.indices.push_back(offset+index);out->mesh.faces.insert(out->mesh.faces.end(),track->faces.begin(),track->faces.end());return out;
}
}
