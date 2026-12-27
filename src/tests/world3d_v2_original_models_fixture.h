/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/* What the presented frame really shows, compared triangle by triangle with the approved catalog. Shared by the in-game tests. */
#include "../bridge_map.h"
#include "../tunnel_map.h"
#include "../tunnelbridge_map.h"
#include "../rail_map.h"
#include "../road_map.h"
#include "../landscape.h"
#include "../world3d/coordinate.h"
#include "../world3d/content/catalog_pack.h"
#include "../world3d/frontend/catalog_infrastructure.h"
#include "../world3d/frontend/catalog_presenter.h"
#include "../world3d/picking/terrain_inspection.h"
#include "../3rdparty/fmt/format.h"
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <set>
namespace {
struct OriginalModels {
	using Frame=World3D::Picking::TerrainInspectionFrame;using Vec3=World3D::Vec3;
	struct Triangle {std::array<Vec3,3> at;std::array<std::array<float,2>,3> uv;World3D::Landscape::SurfaceRole role=World3D::Landscape::SurfaceRole::Ground;bool pictured=false;const World3D::Scene::IndexedCoverage *picture=nullptr;};
	using Shape=std::vector<Triangle>;

	/** The catalog inside the running package, not the one in the source tree. */
	static const World3D::Content::CatalogPack &Pack() {
		static const auto pack=[] {
			const auto root=std::filesystem::path(NSBundle.mainBundle.resourcePath.fileSystemRepresentation);std::string bytes;
			for(const auto &file:std::filesystem::recursive_directory_iterator(root))if(file.path().filename()=="catalog.pack"){std::ifstream in(file.path(),std::ios::binary);bytes.assign(std::istreambuf_iterator<char>(in),{});}
			auto read=World3D::Content::ReadCatalogPack(bytes);OriginalNeed(bool(read),"the package has no readable catalog");return read.Value();
		}();
		return *pack;
	}
	static const World3D::Content::CatalogModel &Model(const std::string &state) {
		const auto *model=Pack().State(state);if(!model)model=Pack().Model(state);
		OriginalNeed(model,"the catalog has no "+state);return *model;
	}
	/** Height of the ground as the game itself computes it, foundations included. */
	static float Ground(TileIndex tile,float x,float z) {
		const auto pixel=[](float value){return std::clamp(int(value*16),0,15);};
		return GetSlopePixelZ(TileX(tile)*16+pixel(x),TileY(tile)*16+pixel(z))/8.f*World3D::Coordinate::HEIGHT_SCALE;
	}
	/** Picture corners of every triangle of the roads, rails, crossings, bridges and tunnels. */
	static const std::set<std::array<std::array<float,2>,3>> &WayPictures() {
		static const auto out=[] {
			std::set<std::array<std::array<float,2>,3>> all;
			const auto add=[&](const World3D::Content::CatalogMesh &mesh){for(size_t i=0;i<mesh.indices.size();i+=3)all.insert({mesh.vertices[mesh.indices[i]].uv,mesh.vertices[mesh.indices[i+1]].uv,mesh.vertices[mesh.indices[i+2]].uv});};
			for(const auto &[state,model]:Pack().states) {
				const bool number=state.size()>5 && std::isdigit(uint8_t(state[5]));
				if(((state.starts_with("road-") || state.starts_with("rail-")) && number) || state.starts_with("crossing-") || state.starts_with("tunnel-"))add(model->body);
			}
			for(const auto &[name,model]:Pack().models)if(name.starts_with("bridge-")){add(model.body);add(model.legs);}
			return all;
		}();
		return out;
	}
	/** The game's palette as the graphics card uses it for everything without a company colour. */
	static const World3D::Scene::IndexedPaletteLut *Palette(const Frame &frame) {
		for(const auto &entry:frame.indexed_terrain)if(entry.coverage)return &entry.coverage->lut;
		return nullptr;
	}
	/** Triangles drawn on a tile for its ways, bridges, tunnels, fences and signals; a bridge is asked for by its role. */
	static Shape Tile(const Frame &frame,TileIndex tile) {
		Shape out;const uint32_t x=TileX(tile),y=TileY(tile);
		const auto read=[&](const World3D::Landscape::TerrainMesh &mesh,const World3D::Scene::IndexedCoverage *picture) {
			for(size_t face=0;face<mesh.faces.size();++face)if(mesh.faces[face].x==x && mesh.faces[face].y==y) {
				Triangle t;t.role=mesh.faces[face].role;
				for(unsigned c=0;c<3;++c){const auto &v=mesh.vertices[mesh.indices[3*face+c]];t.at[c]=v.position;t.uv[c]=v.uv;}
				t.picture=picture;t.pictured=picture || WayPictures().contains(t.uv);
				out.push_back(t);
			}
		};
		for(const auto &entry:frame.indexed_terrain)read(*entry.mesh,entry.coverage.get());
		for(const auto &mesh:frame.meshes)read(*mesh,nullptr);
		return out;
	}
	/** Triangles of a building, station or vehicle. */
	static Shape Object(const Frame &frame,World3D::RenderObjectKey key) {
		Shape out;
		for(const auto &facet:frame.ObjectFacets())if(facet.key==key || facet.render_key==key)out.push_back({facet.positions,facet.uv0,World3D::Landscape::SurfaceRole::Ground,bool(facet.coverage),facet.coverage.get()});
		return out;
	}
	static std::optional<World3D::Bounds3> Bounds(const Shape &shape) {
		if(shape.empty())return {};
		World3D::Bounds3 out{shape.front().at[0],shape.front().at[0]};
		for(const auto &t:shape)for(const auto &p:t.at){out.min={std::min(out.min.x,p.x),std::min(out.min.y,p.y),std::min(out.min.z,p.z)};out.max={std::max(out.max.x,p.x),std::max(out.max.y,p.y),std::max(out.max.z,p.z)};}
		return out;
	}
	/** Where the whole mesh is drawn with its own picture, in its own order. Accept judges every drawn point against its model point. */
	template <typename F> static bool Drawn(const Shape &shape,const World3D::Content::CatalogMesh &mesh,F &&accept) {
		const size_t count=mesh.indices.size()/3;
		for(size_t from=0;count && from+count<=shape.size();++from) {
			bool same=true;
			for(size_t i=0;same && i<count;++i)for(unsigned c=0;same && c<3;++c) {
				const auto &v=mesh.vertices[mesh.indices[3*i+c]];const auto &t=shape[from+i];
				same=t.uv[c]==v.uv && accept(v.position,t.at[c]);
			}
			if(same)return true;
		}
		return false;
	}
	/** A model lying on the tile's own surface: nothing floats and nothing sinks. */
	static bool OnGround(const Shape &shape,TileIndex tile,const World3D::Content::CatalogMesh &mesh,bool tram=false) {
		return Drawn(shape,mesh,[&](Vec3 model,Vec3 at) {
			return std::abs(at.x-model.x-TileX(tile))<1e-3f && std::abs(at.z-model.z-TileY(tile))<1e-3f && std::abs(at.y-(tram?World3D::Frontend::TramHeight(model.y):model.y)-Ground(tile,model.x,model.z))<.045f;
		});
	}
	/** Names of the ways the game keeps on a tile, read from the map itself. */
	static std::vector<std::string> WayStates(TileIndex tile) {
		std::vector<std::string> out;
		const auto trams=[&](unsigned under){if(HasTileRoadType(tile,RoadTramType::Tram))out.push_back(fmt::format("road-1-{}/{}",GetRoadBits(tile,RoadTramType::Tram).base(),under));};
		if(IsPlainRailTile(tile))out.push_back(fmt::format("rail-{}-{}/0",GetRailType(tile),GetTrackBits(tile).base()));
		else if(IsLevelCrossingTile(tile)){out.push_back(fmt::format("crossing-{}-{}/{}",GetRailType(tile),GetCrossingRoadAxis(tile)==Axis::X?1:0,IsCrossingBarred(tile)?1:0));trams(2);}
		else if(IsNormalRoadTile(tile)) {
			const bool white=IsOnSnowOrDesert(tile),road=HasTileRoadType(tile,RoadTramType::Road);const auto side=GetRoadside(tile);
			const bool paved=side!=Roadside::Barren && side!=Roadside::Grass && side!=Roadside::GrassRoadWorks;
			if(road)out.push_back(fmt::format("road-0-{}/{}",GetRoadBits(tile,RoadTramType::Road).base(),paved?1:white?2:0));
			trams(road?2:white?1:0);
		}
		return out;
	}
	/** Reports what is wrong with the ways and signals of a tile, or nothing. */
	static std::string CheckWays(const Frame &frame,TileIndex tile) {
		const auto shape=Tile(frame,tile);
		for(const auto &state:WayStates(tile))if(!OnGround(shape,tile,Model(state).body,state.starts_with("road-1-"))){const auto box=Bounds(shape).value_or(World3D::Bounds3{});return fmt::format("{} is not drawn on the ground {}: {} triangles, {} pictured, heights {} to {}",state,Ground(tile,.5f,.5f),shape.size(),std::ranges::count_if(shape,&Triangle::pictured),box.min.y,box.max.y);}
		if(IsPlainRailTile(tile) && HasSignals(tile))for(const auto track:GetTrackBits(tile))for(const auto dir:{TrackToTrackdir(track),ReverseTrackdir(TrackToTrackdir(track))}) {
			if(!HasSignalOnTrackdir(tile,dir))continue;
			const auto state=fmt::format("signal-{}-{}/{}",to_underlying(GetSignalType(tile,track)),GetSignalVariant(tile,track)==SignalVariant::Semaphore?1:0,GetSignalStateByTrackdir(tile,dir)==SignalState::Green?1:0);
			if(!Turned(shape,Model(state).body))return state+" does not stand by its track";
		}
		return {};
	}
	/** Tracks laid into a road must lie above its surface; reports the share that can be seen from above. */
	static std::string CheckTracksInRoad(const Frame &frame,TileIndex tile) {
		if(!IsNormalRoadTile(tile) || !HasTileRoadType(tile,RoadTramType::Road) || !HasTileRoadType(tile,RoadTramType::Tram))return {};
		using Uv=std::array<std::array<float,2>,3>;const auto shape=Tile(frame,tile);std::set<Uv> road,tram;std::string name;
		for(const auto &state:WayStates(tile)) {
			const auto &mesh=Model(state).body;auto &into=state.starts_with("road-1-")?tram:road;if(state.starts_with("road-0-"))name=state;
			for(size_t i=0;i<mesh.indices.size();i+=3)into.insert({mesh.vertices[mesh.indices[i]].uv,mesh.vertices[mesh.indices[i+1]].uv,mesh.vertices[mesh.indices[i+2]].uv});
		}
		size_t all=0,seen=0;
		for(const auto &t:shape) {
			if(!tram.contains(t.uv) || road.contains(t.uv))continue;
			const Vec3 centre{(t.at[0].x+t.at[1].x+t.at[2].x)/3,(t.at[0].y+t.at[1].y+t.at[2].y)/3,(t.at[0].z+t.at[1].z+t.at[2].z)/3};
			const float over=centre.y-Ground(tile,centre.x-TileX(tile),centre.z-TileY(tile));if(over<.0115f || over>.03f)continue; // Only the rails, neither the paving nor the posts.
			const World3D::Ray3 ray{{centre.x,centre.y+.05f,centre.z},{0,-1,0}};const auto own=World3D::Picking::RayTriangle(ray,t.at[0],t.at[1],t.at[2]);if(!own)continue;
			++all;seen+=std::ranges::none_of(shape,[&](const auto &other){const auto hit=World3D::Picking::RayTriangle(ray,other.at[0],other.at[1],other.at[2]);return hit && hit->distance<own->distance-1e-5;});
		}
		return !all?"the tram tracks are missing in "+name:seen*2<all?"the road surface "+name+" hides "+std::to_string(all-seen)+" of "+std::to_string(all)+" parts of the tram tracks":std::string{};
	}
	/** A signal may be turned and moved, so only its size and shape are compared. Shapes without area are not kept for picking. */
	static bool Turned(const Shape &shape,const World3D::Content::CatalogMesh &mesh) {
		const auto edge=[](Vec3 a,Vec3 b){return std::array<float,2>{std::hypot(a.x-b.x,a.z-b.z),b.y-a.y};};
		const auto alike=[](const auto &a,const auto &b){return std::abs(a[0]-b[0])<1e-3f && std::abs(a[1]-b[1])<1e-3f;};
		std::vector<std::array<Vec3,3>> want;
		for(size_t i=0;i<mesh.indices.size();i+=3) {
			std::array<Vec3,3> p;for(unsigned c=0;c<3;++c)p[c]=mesh.vertices[mesh.indices[i+c]].position;
			const Vec3 u{p[1].x-p[0].x,p[1].y-p[0].y,p[1].z-p[0].z},v{p[2].x-p[0].x,p[2].y-p[0].y,p[2].z-p[0].z};
			if(std::hypot(u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x)>1e-9f)want.push_back(p);
		}
		for(size_t from=0;!want.empty() && from+want.size()<=shape.size();++from) {
			bool same=true;for(size_t i=0;same && i<want.size();++i)for(unsigned c=0;same && c<3;++c)same=alike(edge(want[i][c],want[i][(c+1)%3]),edge(shape[from+i].at[c],shape[from+i].at[(c+1)%3])) && alike(edge(want[0][0],want[i][c]),edge(shape[from].at[0],shape[from+i].at[c]));
			if(same)return true;
		}
		return false;
	}
	/** Middle of a visible part of the ways of a tile that the mouse really hits. */
	static bool WayPicked(World3DLandscapeRuntime &runtime,TileIndex tile) {
		using namespace World3D;const auto &frame=runtime.InspectionFrame();const auto key=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,tile.base());
		const auto canvas=Backend::GuiCanvasCoordinates(frame.extent,_screen.width,_screen.height);if(!canvas)return false;
		for(const auto &t:Tile(frame,tile)) {
			if(!t.pictured)continue;
			const Vec3 centre{(t.at[0].x+t.at[1].x+t.at[2].x)/3,(t.at[0].y+t.at[1].y+t.at[2].y)/3,(t.at[0].z+t.at[1].z+t.at[2].z)/3};
			const auto point=Picking::SelectionScreenPoint(frame.camera,{centre,centre},frame.viewport);if(!point)continue;
			const auto at=Backend::ToDrawable(*point,*canvas);if(FindWindowFromPt(at.x,at.y)!=GetMainWindow())continue;
			const auto hit=runtime.PickScene(at,frame.extent,_screen.width,_screen.height,frame.generation,frame.source);if(hit && hit->key==key)return true;
		}
		return false;
	}
	/** Everything of the ground, plain and pictured. */
	static std::vector<std::shared_ptr<const World3D::Landscape::TerrainMesh>> Meshes(const Frame &frame) {
		auto out=frame.meshes;for(const auto &entry:frame.indexed_terrain)out.push_back(entry.mesh);return out;
	}
	/** Two faces of different colours that look the same way from the same place, in sight of the viewer: the graphics card shows now one and now the other. */
	struct Flicker {double area=0;size_t pairs=0;Vec3 where{};};
	/** Every such place in the frame, named by what stands there and by the two that compete. */
	static std::map<std::string,Flicker> Flickers(const Frame &frame) {
		struct Face {std::array<Vec3,3> at;std::array<std::array<float,2>,3> uv;std::array<double,3> normal;double plane;std::string source;const void *picture;};
		std::vector<Face> faces;std::map<std::pair<int,int>,std::vector<size_t>> cells;
		const auto add=[&](Face face) {
			const auto &p=face.at;const std::array<double,3> u{p[1].x-p[0].x,p[1].y-p[0].y,p[1].z-p[0].z},v{p[2].x-p[0].x,p[2].y-p[0].y,p[2].z-p[0].z};
			face.normal={u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]};const double length=std::hypot(face.normal[0],face.normal[1],face.normal[2]);if(length<1e-5)return;
			for(auto &n:face.normal)n/=length;face.plane=face.normal[0]*p[0].x+face.normal[1]*p[0].y+face.normal[2]*p[0].z;
			const auto cell=[](float a,float b,float c){return std::pair{int(std::floor(std::min({a,b,c})-.001f)),int(std::floor(std::max({a,b,c})+.001f))};};const auto [x0,x1]=cell(p[0].x,p[1].x,p[2].x);const auto [z0,z1]=cell(p[0].z,p[1].z,p[2].z);
			for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x)cells[{x,z}].push_back(faces.size());
			faces.push_back(std::move(face));
		};
		const auto ground=[&](const World3D::Landscape::TerrainMesh &mesh,const void *picture,const char *name) {
			for(size_t i=0;i<mesh.faces.size();++i) {
				Face face;for(unsigned c=0;c<3;++c){const auto &v=mesh.vertices[mesh.indices[3*i+c]];face.at[c]=v.position;face.uv[c]=v.uv;}
				face.picture=picture;face.source=std::string(name)+(mesh.faces[i].wall?" wall":" top")+" role "+std::to_string(unsigned(mesh.faces[i].role))+(WayPictures().contains(face.uv)?" way":"");add(std::move(face));
			}
		};
		for(const auto &entry:frame.indexed_terrain)ground(*entry.mesh,entry.coverage.get(),"pictured ground");
		for(const auto &mesh:frame.meshes)ground(*mesh,nullptr,"plain ground");
		for(const auto &facet:frame.ObjectFacets())if(facet.key.category!=World3D::RenderObjectCategory::Vehicle)add({facet.positions,facet.uv0,{},0,"object "+std::to_string(unsigned(facet.key.category))+(facet.render_key.IsValid() && facet.render_key!=facet.key?" slab":""),facet.coverage.get()});
		std::map<std::string,Flicker> out;
		for(const auto &[cell,list]:cells)for(size_t i=0;i<list.size();++i)for(size_t j=i+1;j<list.size();++j) {
			const auto &a=faces[list[i]],&b=faces[list[j]];if(a.normal[0]*b.normal[0]+a.normal[1]*b.normal[1]+a.normal[2]*b.normal[2]<.99999 || std::abs(a.plane-b.plane)>5e-4)continue;
			// Cut one triangle by the edges of the other and by the tile, seen along the main direction of the plane.
			const unsigned drop=std::abs(a.normal[0])>.6?0:std::abs(a.normal[1])>.6?1:2;using P=std::array<double,2>;
			const auto flat=[&](Vec3 p){const std::array<double,3> all{p.x,p.y,p.z};return P{all[(drop+1)%3],all[(drop+2)%3]};};
			std::vector<P> shape{flat(a.at[0]),flat(a.at[1]),flat(a.at[2])};const std::array<P,3> by{flat(b.at[0]),flat(b.at[1]),flat(b.at[2])};
			const auto cut=[&](auto &&inside){std::vector<P> next;for(size_t k=0;k<shape.size();++k){const auto p=shape[k],q=shape[(k+1)%shape.size()];const double u=inside(p),v=inside(q);if(u>=0)next.push_back(p);if((u>0 && v<0) || (u<0 && v>0)){const double t=u/(u-v);next.push_back({p[0]+t*(q[0]-p[0]),p[1]+t*(q[1]-p[1])});}}shape=std::move(next);};
			const double side=(by[1][0]-by[0][0])*(by[2][1]-by[0][1])-(by[1][1]-by[0][1])*(by[2][0]-by[0][0])<0?-1:1;
			for(unsigned c=0;c<3;++c)cut([&](P p){const auto &q=by[c],&r=by[(c+1)%3];return side*((r[0]-q[0])*(p[1]-q[1])-(r[1]-q[1])*(p[0]-q[0]));});
			double area=0;for(size_t k=2;k<shape.size();++k)area+=std::abs((shape[k-1][0]-shape[0][0])*(shape[k][1]-shape[0][1])-(shape[k-1][1]-shape[0][1])*(shape[k][0]-shape[0][0]))/2;
			if(area<1e-4)continue;
			std::array<double,3> middle{};for(const auto &p:shape){middle[(drop+1)%3]+=p[0]/shape.size();middle[(drop+2)%3]+=p[1]/shape.size();}
			middle[drop]=(a.plane-a.normal[(drop+1)%3]*middle[(drop+1)%3]-a.normal[(drop+2)%3]*middle[(drop+2)%3])/a.normal[drop];
			// A pair that touches several tiles is counted in the one its middle lies in.
			if(std::pair{int(std::floor(middle[0]-1e-3*a.normal[0])),int(std::floor(middle[2]-1e-3*a.normal[2]))}!=cell)continue;
			const auto texel=[&](const Face &f) {
				const std::array<P,3> q{flat(f.at[0]),flat(f.at[1]),flat(f.at[2])};const P m{middle[(drop+1)%3],middle[(drop+2)%3]};
				const double d=(q[1][1]-q[2][1])*(q[0][0]-q[2][0])+(q[2][0]-q[1][0])*(q[0][1]-q[2][1]);if(!d)return 0;
				const double u=((q[1][1]-q[2][1])*(m[0]-q[2][0])+(q[2][0]-q[1][0])*(m[1]-q[2][1]))/d,v=((q[2][1]-q[0][1])*(m[0]-q[2][0])+(q[0][0]-q[2][0])*(m[1]-q[2][1]))/d;const auto &map=Pack().indices;
				const auto at=[&](unsigned axis,uint32_t size){return std::min(size_t(std::max(0.,(u*f.uv[0][axis]+v*f.uv[1][axis]+(1-u-v)*f.uv[2][axis])*size)),size_t(size-1));};return int(map.bytes[at(1,map.height)*map.width+at(0,map.width)]);
			};
			const auto wall=[](const Face &f){return f.source.find("wall")!=std::string::npos;};const bool soil=wall(a)!=wall(b);if(!soil && texel(a)==texel(b))continue;
			bool open=false;
			for(const auto &[dx,dz]:{std::pair{.58f,.58f},{.58f,-.58f},{-.58f,.58f},{-.58f,-.58f}}) {
				const Vec3 to{dx,.57f,dz};if(to.x*a.normal[0]+to.y*a.normal[1]+to.z*a.normal[2]<.05)continue;
				const World3D::Ray3 ray{{float(middle[0]+.002*a.normal[0]),float(middle[1]+.002*a.normal[1]),float(middle[2]+.002*a.normal[2])},to};bool hidden=false;
				for(int step=0;step<3 && !hidden;++step)for(const auto &[nx,nz]:{std::pair{0,0},{1,0},{0,1}})if(const auto near=cells.find({cell.first+(dx>0?1:-1)*(step+nx),cell.second+(dz>0?1:-1)*(step+nz)});near!=cells.end())for(const auto k:near->second) {
					const auto &p=faces[k].at;if(const auto hit=World3D::Picking::RayTriangle(ray,p[0],p[2],p[1]))hidden|=hit->distance<4;if(const auto hit=World3D::Picking::RayTriangle(ray,p[0],p[1],p[2]))hidden|=hit->distance<4;if(hidden)break;
				}
				open|=!hidden;
			}
			if(!open)continue;
			const auto tile=TileXY(std::clamp(cell.first,0,int(Map::MaxX())),std::clamp(cell.second,0,int(Map::MaxY())));
			auto names=std::minmax(a.source,b.source);
			auto &entry=out[fmt::format("tile type {} {} {}: {} / {}",unsigned(GetTileType(tile)),GetTileSlope(tile)==SLOPE_FLAT?"flat":"sloped",drop==1?"top":"side",names.first,names.second)];
			entry.area+=area;++entry.pairs;entry.where={float(middle[0]),float(middle[1]),float(middle[2])};
		}
		return out;
	}
	static void CheckFlickers(const Frame &frame,const std::string &name) {
		static std::map<std::string,double> known;const auto all=Flickers(frame);
		for(const auto &[what,f]:all)if(f.area>known[what]*1.05 && (known[what]=f.area)>0)std::printf("Flicker %s: %s area=%.4f pairs=%zu at %.3f,%.3f,%.3f\n",name.c_str(),what.c_str(),f.area,f.pairs,f.where.x,f.where.y,f.where.z);
		std::fflush(stdout);
		for(const auto &[what,f]:all)OriginalNeed(f.area<=.01 || what.find(" wall")==std::string::npos,"flickers at a levelled wall: "+what);
	}
	/** Edges of one shape that pass through a face of the other: 0 means a clear space between them. */
	static size_t Crossings(const Shape &a,const Shape &b) {
		size_t out=0;
		const auto edges=[&](const Shape &from,const Shape &through) {
			for(const auto &t:from)for(unsigned c=0;c<3;++c) {
				const Vec3 p=t.at[c],q=t.at[(c+1)%3];const double length=std::hypot(q.x-p.x,q.y-p.y,q.z-p.z);if(length<1e-4)continue;
				const World3D::Ray3 ray{p,{float((q.x-p.x)/length),float((q.y-p.y)/length),float((q.z-p.z)/length)}};
				for(const auto &face:through)if(const auto hit=World3D::Picking::RayTriangle(ray,face.at[0],face.at[1],face.at[2]);hit && hit->distance>1e-3 && hit->distance<length-1e-3){++out;break;}
			}
		};
		edges(a,b);edges(b,a);return out;
	}
	/** Splits the bridge over a tile into what hangs at the deck and the supports that reach down from it. */
	static std::pair<Shape,Shape> DeckAndSupports(const Frame &frame,TileIndex tile) {
		std::pair<Shape,Shape> out;const float under=GetBridgeHeight(GetNorthernBridgeEnd(tile))*World3D::Coordinate::HEIGHT_SCALE-.13f; // No beam under a deck hangs lower.
		for(auto &t:Tile(frame,tile))if(t.role==World3D::Landscape::SurfaceRole::Bridge)(std::ranges::all_of(t.at,[&](const auto &p){return p.y>=under;})?out.first:out.second).push_back(std::move(t));
		return out;
	}
	/** Reports a bridge deck, tunnel portal or its missing model over a tile. */
	static std::string CheckBridge(const Frame &frame,TileIndex tile) {
		using World3D::Landscape::SurfaceRole;
		const bool head=IsBridgeTile(tile),over=!head && IsBridgeAbove(tile),portal=IsTunnelTile(tile);if(!head && !over && !portal)return {};
		Shape shape=Tile(frame,tile);std::erase_if(shape,[&](const auto &t){return t.role!=(portal?SurfaceRole::Tunnel:SurfaceRole::Bridge);});
		if(portal) {
			const auto transport=GetTunnelBridgeTransportType(tile);const unsigned family=transport==TransportType::Rail?unsigned(GetRailType(tile)):HasTileRoadType(tile,RoadTramType::Road)?4:5;
			const auto state=fmt::format("tunnel-{}/{}",family,to_underlying(GetTunnelBridgeDirection(tile)));const float base=GetTileZ(tile)*World3D::Coordinate::HEIGHT_SCALE;
			return Drawn(shape,Model(state).body,[&](Vec3 model,Vec3 at){return std::hypot(at.x-model.x-TileX(tile),at.y-model.y-base,at.z-model.z-TileY(tile))<2e-3f;})?std::string{}:state+" is not drawn in its hillside";
		}
		const auto ramp=head?tile:GetNorthernBridgeEnd(tile);const float deck=GetBridgeHeight(ramp)*World3D::Coordinate::HEIGHT_SCALE;
		if(GetTunnelBridgeTransportType(ramp)==TransportType::Water)return shape.empty()?"the aqueduct is missing":"";
		const auto family=fmt::format("bridge-{}",GetBridgeType(ramp));
		for(const char *part:head?std::vector<const char *>{"ramp-up","ramp-down"}:std::vector<const char *>{"first","middle","last"}) {
			const auto &model=Model(family+"/"+part);
			if(Drawn(shape,model.body,[&](Vec3 want,Vec3 at){return at.x>=TileX(tile)-.2f && at.x<=TileX(tile)+1.2f && at.z>=TileY(tile)-.2f && at.z<=TileY(tile)+1.2f && std::abs(at.y-want.y-deck)<(head?World3D::Coordinate::HEIGHT_SCALE+2e-3f:2e-3f);}))return {};
		}
		const auto box=Bounds(shape).value_or(World3D::Bounds3{});return fmt::format("{} is not drawn at the height of its deck {}: {} triangles, heights {} to {}",family,deck,shape.size(),box.min.y,box.max.y);
	}
	/** Where the snapshot places a structure, drawn or not yet in view. */
	static World3D::Bounds3 Place(const Frame &frame,World3D::RenderObjectKey key) {
		std::optional<World3D::Bounds3> out;
		for(const auto &[address,chunk]:*frame.source->chunks)for(const auto &record:*chunk.structures)if(record.key==key) {
			const float x=float(record.x),z=float(record.y),y=GetTileZ(TileXY(record.x,record.y))*World3D::Coordinate::HEIGHT_SCALE,w=float(std::max<unsigned>(record.footprint_x,1)),l=float(std::max<unsigned>(record.footprint_y,1));
			if(!out)out=World3D::Bounds3{{x,y,z},{x+w,y+.5f,z+l}};
			out->min={std::min(out->min.x,x),std::min(out->min.y,y),std::min(out->min.z,z)};out->max={std::max(out->max.x,x+w),std::max(out->max.y,y+.5f),std::max(out->max.z,z+l)};
		}
		OriginalNeed(bool(out),"the snapshot does not know the structure");return *out;
	}
	/** Every tile of a structure stands at its place with its exact model. Returns its bounds, or an empty box with the reason. */
	static std::optional<World3D::Bounds3> CheckStructure(const Frame &frame,World3D::RenderObjectKey key,std::string &why) {
		const auto shape=Object(frame,key);size_t tiles=0;bool visible=false;
		for(const auto &[address,chunk]:*frame.source->chunks)for(const auto &record:*chunk.structures) {
			if(record.key!=key || record.x/16!=address.x || record.y/16!=address.y)continue;
			const auto state=World3D::Frontend::CatalogStructureState(record);if(!state){why="a structure without a catalog name";return {};}
			const auto &model=Model(*state);const auto tile=TileXY(record.x,record.y);++tiles;
			if(model.body.Empty())continue;
			visible=true;if(shape.empty()){why=*state+" is not drawn at all";return {};}
			// A building may level a slope, so it stands between the lowest and the highest corner; the slab adds one native pixel.
			float low=INFINITY,high=-INFINITY;for(uint32_t y=0;y<std::max<uint32_t>(record.footprint_y,1);++y)for(uint32_t x=0;x<std::max<uint32_t>(record.footprint_x,1);++x){const auto at=TileXY(record.x+x,record.y+y);low=std::min(low,GetTileZ(at)*World3D::Coordinate::HEIGHT_SCALE);high=std::max(high,GetTileMaxZ(at)*World3D::Coordinate::HEIGHT_SCALE);}
			std::optional<float> deck;for(const auto at:{tile,TileXY(TileX(tile)+1,TileY(tile)),TileXY(TileX(tile),TileY(tile)+1),TileXY(TileX(tile)-1,TileY(tile)),TileXY(TileX(tile),TileY(tile)-1)})if(IsBridgeAbove(at))deck=GetBridgeHeight(GetNorthernBridgeEnd(at))*World3D::Coordinate::HEIGHT_SCALE;
			if(!Drawn(shape,model.body,[&](Vec3 want,Vec3 at){const float lift=at.y-want.y;const bool squeezed=deck && at.y<*deck && at.y>low+std::min(want.y,.1f)-1e-3f; // The roof gives way to the lowest bridges.
				return std::abs(at.x-want.x-record.x)<1e-3f && std::abs(at.z-want.z-record.y)<1e-3f && lift<high+.05f && (lift>low-1e-3f || squeezed);})){why=*state+" is not drawn at "+std::to_string(TileX(tile))+","+std::to_string(TileY(tile));return {};}
		}
		if(!tiles){why="the snapshot does not know it";return {};}
		return visible?Bounds(shape):std::optional(Place(frame,key)); // The station of an oil rig has no body of its own.
	}
};
}
