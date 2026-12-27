/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/* Builds one of everything in a new world and compares the drawn 3D world with the game's map: first as built, then after
 * saving and loading, then after tearing it down. Every picture is judged by the test, no human is needed. No physical focus. */
#include "../fileio_func.h"
#include "../fios.h"
#include "../saveload/saveload.h"
#include "../saveload/saveload_func.h"
#include "../aircraft.h"
#include "../ship.h"
#include "../depot_map.h"
#include "../world3d/picking/pick_bvh.h"
namespace {
struct OriginalWorldProbe {
	enum class Stage {Built,Loaded,Cleared};
	OriginalGalleryProbe gallery;
	Stage stage=Stage::Built;
	unsigned phase=0;size_t shot=0;bool drained=false,turned=false;uint64_t present=0,started=0,epoch=0;
	std::map<std::string,TileIndex> tiles_of; ///< Where the vehicles stopped.
	std::vector<uint64_t> shapes;       ///< What each target showed before saving.
	std::set<std::string> problems;     ///< Every kind of fault once, so that one run tells everything.
	size_t tiles=0,structures=0,ways=0,bridges=0,vehicles=0,trees=0,samples=0,exact=0,backwards=0,ground=0,ground_exact=0,holes=0,clashes=0;

	void Problem(const std::string &where,const std::string &what) {
		if(this->problems.size()<60 && this->problems.insert(where+": "+what).second){std::printf("World problem %s: %s\n",where.c_str(),what.c_str());std::fflush(stdout);}
	}
	/** Pixel of a point of the world, or nothing outside the picture. */
	static std::optional<World3D::Backend::DrawablePoint> Pixel(const OriginalModels::Frame &frame,World3D::Vec3 p) {
		const auto at=World3D::Picking::SelectionScreenPoint(frame.camera,{p,p},frame.viewport);if(!at)return {};
		const auto pixel=World3D::Backend::ToDrawable(*at,frame.extent);const auto area=World3D::Backend::ToDrawableRect(frame.viewport,frame.extent);
		return pixel.x>area.left+8 && pixel.y>area.top+8 && pixel.x+8<area.left+int(area.width) && pixel.y+8<area.top+int(area.height)?std::optional(pixel):std::nullopt;
	}
	static bool Seen(const OriginalModels::Frame &frame,TileIndex tile) {return bool(Pixel(frame,{TileX(tile)+.5f,OriginalModels::Ground(tile,.5f,.5f),TileY(tile)+.5f}));}
	/** The model picture's colour at a point, or nothing where a neighbouring picture point or a moving palette colour could be right too. */
	static std::optional<std::array<uint8_t,3>> Colour(const World3D::Scene::TextureDescriptor &map,const World3D::Scene::IndexedPaletteLut &palette,const std::array<std::array<float,2>,3> &uv,const std::array<double,3> &weight) {
		std::array<double,2> texel{};
		for(unsigned axis=0;axis<2;++axis){for(unsigned c=0;c<3;++c)texel[axis]+=weight[c]*uv[c][axis];texel[axis]*=axis?map.height:map.width;const double part=texel[axis]-std::floor(texel[axis]);if(part<.15 || part>.85)return {};}
		const auto index=map.bytes[size_t(texel[1])*map.width+size_t(texel[0])];if(!index || index>=227)return {};
		const auto *want=palette.rgba.data()+4*index;return std::array<uint8_t,3>{want[0],want[1],want[2]};
	}
	/** Colour number a model picture has at a point. */
	static uint8_t Texel(const std::array<std::array<float,2>,3> &uv,const std::array<double,3> &weight) {
		const auto &map=OriginalModels::Pack().indices;double u=0,v=0;for(unsigned c=0;c<3;++c){u+=weight[c]*uv[c][0];v+=weight[c]*uv[c][1];}
		return map.bytes[std::min(size_t(v*map.height),size_t(map.height-1))*map.width+std::min(size_t(u*map.width),size_t(map.width-1))];
	}
	static bool Same(const std::array<uint8_t,3> &want,const uint8_t *shown) {for(unsigned c=0;c<3;++c)if(std::abs(int(want[c])-int(shown[c]))>2)return false;return true;}

	/** The map says what must stand here; the frame must show exactly that and nothing else. */
	void CheckMap(const OriginalModels::Frame &frame,const OriginalGalleryProbe::Target &target) {
		using namespace World3D;const auto rect=TileArea(target.tile,std::max(1,int(target.w)),std::max(1,int(target.h)));
		std::map<uint32_t,RenderObjectKey> owners;std::map<uint32_t,std::string> kinds;
		for(const auto &[address,chunk]:*frame.source->chunks)for(const auto &s:*chunk.structures)if(s.kind!=Snapshot::StructureClass::TunnelPortal && s.kind!=Snapshot::StructureClass::None)
			for(unsigned y=0;y<std::max<unsigned>(s.footprint_y,1);++y)for(unsigned x=0;x<std::max<unsigned>(s.footprint_x,1);++x)if(owners.emplace(TileXY(s.x+x,s.y+y).base(),s.key).second)kinds[TileXY(s.x+x,s.y+y).base()]="kind "+std::to_string(unsigned(s.kind))+" type "+std::to_string(s.type_id)+" of "+std::to_string(s.x)+","+std::to_string(s.y);
		std::set<RenderObjectKey> done;
		for(const auto tile:rect) {
			if(!Seen(frame,tile))continue;
			++this->tiles;const auto place=target.name+" "+std::to_string(TileX(tile))+","+std::to_string(TileY(tile));
			const bool building=IsTileType(tile,TileType::House) || IsTileType(tile,TileType::Industry) || IsTileType(tile,TileType::Object) || IsTileType(tile,TileType::Station) || IsRailDepotTile(tile) || IsRoadDepotTile(tile) || IsShipDepotTile(tile) || (IsTileType(tile,TileType::Water) && IsLock(tile));
			const auto owner=owners.find(tile.base());
			if(building!=(owner!=owners.end())){this->Problem(place,building?"a building of the map is unknown to the 3D world"+(IsTileType(tile,TileType::House)?" house "+std::to_string(GetHouseType(tile)):" tile type "+std::to_string(unsigned(GetTileType(tile)))):"the 3D world keeps a building the map does not have, "+kinds[tile.base()]+" on tile type "+std::to_string(unsigned(GetTileType(tile))));continue;}
			if(building && done.insert(owner->second).second){std::string why;if(OriginalModels::CheckStructure(frame,owner->second,why))++this->structures;else this->Problem(place,why);}
			if(!OriginalModels::WayStates(tile).empty()){const auto why=OriginalModels::CheckWays(frame,tile);if(why.empty())++this->ways;else this->Problem(place,why);}
			if(const auto why=OriginalModels::CheckTracksInRoad(frame,tile);!why.empty())this->Problem(target.name,why);
			if(IsBridgeTile(tile) || IsBridgeAbove(tile) || IsTunnelTile(tile)){const auto why=OriginalModels::CheckBridge(frame,tile);if(why.empty())++this->bridges;else this->Problem(place,why);}
			if(IsTileType(tile,TileType::Trees)) {
				const Bounds3 none{{INFINITY,INFINITY,INFINITY},{-INFINITY,-INFINITY,-INFINITY}};auto box=none;const auto key=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,tile.base());for(const auto &group:frame.instanced)group->Extend(key,box);
				if(box.max.y>box.min.y)++this->trees;else this->Problem(place,"the trees are missing");
			}
		}
		for(const auto *v:Vehicle::Iterate()) {
			if(v->type==VehicleType::Effect || v->type==VehicleType::Disaster || v->vehstatus.Test(VehState::Hidden) || !IsInsideMM(v->x_pos/16,TileX(target.tile),TileX(target.tile)+rect.w) || !IsInsideMM(v->y_pos/16,TileY(target.tile),TileY(target.tile)+rect.h))continue;
			if((v->type==VehicleType::Aircraft && !Aircraft::From(v)->IsNormalAircraft()) || !Pixel(frame,{v->x_pos/16.f,v->z_pos/8.f*World3D::Coordinate::HEIGHT_SCALE,v->y_pos/16.f}))continue;
			const auto shape=OriginalModels::Object(frame,Snapshot::CurrentSourceKey(RenderObjectCategory::Vehicle,v->index.base()));
			if(!shape.empty() && std::ranges::all_of(shape,&OriginalModels::Triangle::pictured))++this->vehicles;else this->Problem(target.name,"vehicle "+std::to_string(v->index.base())+" has no catalog model");
		}
	}
	/** Nothing may stay behind anywhere in the picture. */
	void CheckGhosts(const OriginalModels::Frame &frame,const std::string &name) {
		using namespace World3D;std::set<RenderObjectKey> keys;for(const auto &facet:frame.ObjectFacets())keys.insert(facet.key);
		for(const auto key:keys) {
			const auto id=key.authoritative_id;bool real=true;
			switch(key.category) {
				case RenderObjectCategory::House:real=IsTileType(TileIndex{id},TileType::House);break;
				case RenderObjectCategory::Industry:real=Industry::IsValidID(id);break;
				case RenderObjectCategory::Object:real=::Object::IsValidID(id);break;
				case RenderObjectCategory::Station:real=BaseStation::IsValidID(id);break;
				case RenderObjectCategory::Vehicle:real=Vehicle::IsValidID(id);break;
				case RenderObjectCategory::Tile:real=!IsTileType(TileIndex{id},TileType::Clear) && !IsTileType(TileIndex{id},TileType::Trees) && !IsTileType(TileIndex{id},TileType::Void);break;
				default:break;
			}
			if(!real)this->Problem(name,"a removed object is still drawn, kind "+std::to_string(unsigned(key.category))+" number "+std::to_string(id));
		}
		using Uv=std::array<std::array<float,2>,3>;
		static const auto pictures=[]{std::set<Uv> out;for(const auto &[state,model]:OriginalModels::Pack().states)if(state.starts_with("road-0-") || state.starts_with("road-1-") || state.starts_with("crossing-") || (state.starts_with("rail-") && std::isdigit(uint8_t(state[5]))))for(size_t i=0;i<model->body.indices.size();i+=3){Uv uv;for(unsigned c=0;c<3;++c)uv[c]=model->body.vertices[model->body.indices[i+c]].uv;out.insert(uv);}return out;}();
		for(const auto &mesh:OriginalModels::Meshes(frame))for(size_t face=0;face<mesh->faces.size();++face) {
			const auto &f=mesh->faces[face];const auto tile=TileXY(f.x,f.y);bool real=true;
			if(f.role==Landscape::SurfaceRole::Bridge)real=IsBridgeTile(tile) || IsBridgeAbove(tile);
			else if(f.role==Landscape::SurfaceRole::Tunnel)real=IsTunnelTile(tile);
			else if(IsTileType(tile,TileType::Clear) || IsTileType(tile,TileType::Trees) || IsTileType(tile,TileType::House)){Uv uv;for(unsigned c=0;c<3;++c)uv[c]=mesh->vertices[mesh->indices[3*face+c]].uv;real=!pictures.contains(uv);}
			if(!real){this->Problem(name,"a removed way is still drawn at "+std::to_string(f.x)+","+std::to_string(f.y));}
		}
	}
	/** Names the model a point of the world belongs to. */
	static std::string Part(World3D::Vec3 p) {
		const auto tile=TileXY(uint32_t(std::clamp(p.x,0.f,float(Map::MaxX()))),uint32_t(std::clamp(p.z,0.f,float(Map::MaxY()))));
		if(IsTileType(tile,TileType::House))return " (house "+std::to_string(GetHouseType(tile))+")";
		if(IsTileType(tile,TileType::Industry))return " (industry tile "+std::to_string(GetIndustryGfx(tile))+")";
		if(IsTileType(tile,TileType::Station))return " (station type "+std::to_string(unsigned(GetStationType(tile)))+" picture "+std::to_string(GetStationGfx(tile))+")";
		if(IsTileType(tile,TileType::Object))return " (map object "+std::to_string(GetObjectType(tile))+")";
		return {};
	}
	/** Judges the picture the graphics card made. */
	void CheckPicture(VideoDriver_Cocoa &driver,const OriginalGalleryProbe::Target &target) {
		using namespace World3D;std::string error;World3DVisualCapture image;const auto before=this->problems.size();OriginalNeed(driver.world3d_runtime_owner->CaptureVisual(image,error),error);
		const auto &frame=driver.world3d_landscape_runtime->InspectionFrame();const auto area=Backend::ToDrawableRect(frame.viewport,frame.extent);const Backend::SurfaceExtent local{uint32_t(frame.viewport.width),uint32_t(frame.viewport.height),uint32_t(area.width),uint32_t(area.height)};
		const auto canvas=Backend::GuiCanvasCoordinates(frame.extent,_screen.width,_screen.height);OriginalNeed(bool(canvas),"world test has no window coordinates");
		struct Body {std::vector<const Picking::InspectionFacet *> facets;std::optional<Picking::PickBvh> index;};
		std::map<RenderObjectKey,Body> objects;for(const auto &facet:frame.ObjectFacets())objects[facet.render_key.IsValid()?facet.render_key:facet.key].facets.push_back(&facet);
		struct Score {size_t samples=0,exact=0,backwards=0;Vec3 where{};};std::map<RenderObjectKey,Score> scores;size_t open=0;
		const float floor=0,right=float(Map::SizeX()-2),low=float(Map::SizeY()-2);
		for(uint32_t y=0;y<image.ids.height;y+=3)for(uint32_t x=0;x<image.ids.width;x+=3) {
			const size_t offset=size_t(y)*image.ids.width+x;const auto logical=Backend::ToLogical({int(x),int(y)},frame.extent);const auto gui=Backend::ToDrawable(logical,*canvas);if(FindWindowFromPt(gui.x,gui.y)!=GetMainWindow())continue;
			const auto ray=ScreenPointToRay(frame.camera,{logical.x-frame.viewport.left,logical.y-frame.viewport.top},local);if(!ray)continue;
			if(image.depth[offset]==(image.reverse_depth?0.f:1.f)) {
				// Sea level is the lowest ground, so a ray that meets it inside the map must have met something.
				const float way=ray->direction.y<0?(floor-ray->origin.y)/ray->direction.y:-1,px=ray->origin.x+way*ray->direction.x,pz=ray->origin.z+way*ray->direction.z;
				if(way>0 && px>2 && pz>2 && px<right && pz<low)++open;
				continue;
			}
			const auto *rgb=image.ids.rgba.data()+4*offset;const auto id=image.ids.table.Decode({rgb[0],rgb[1],rgb[2]});if(!id)continue;const auto object=objects.find(id->object);if(object==objects.end() || id->layer!=Scene::RenderLayer::OpaqueObjects)continue;
			std::optional<Picking::TriangleRayHit> nearest;const Picking::InspectionFacet *triangle=nullptr;double reverse=INFINITY;
			auto &body=object->second;
			if(!body.index) {
				std::vector<Bounds3> boxes;for(const auto *facet:body.facets){const auto &p=facet->positions;boxes.push_back({{std::min({p[0].x,p[1].x,p[2].x}),std::min({p[0].y,p[1].y,p[2].y}),std::min({p[0].z,p[1].z,p[2].z})},{std::max({p[0].x,p[1].x,p[2].x}),std::max({p[0].y,p[1].y,p[2].y}),std::max({p[0].z,p[1].z,p[2].z})}});}
				body.index=Picking::PickBvh::Build(boxes);OriginalNeed(bool(body.index),"world test cannot index an object");
			}
			for(const auto i:body.index->Query(*ray)){const auto *facet=body.facets[i];const auto hit=Picking::RayTriangle(*ray,facet->positions[0],facet->positions[1],facet->positions[2]);if(hit && (!nearest || hit->distance<nearest->distance)){nearest=hit;triangle=facet;}
				if(const auto back=Picking::RayTriangle(*ray,facet->positions[0],facet->positions[2],facet->positions[1]))reverse=std::min(reverse,double(back->distance));
			}
			// A face turned away from the viewer in front of everything else is one the graphics card leaves out.
			if(reverse<(nearest?nearest->distance:INFINITY)-1e-3){auto &score=scores[id->object];++score.backwards;score.where={float(ray->origin.x+reverse*ray->direction.x),float(ray->origin.y+reverse*ray->direction.y),float(ray->origin.z+reverse*ray->direction.z)};}
			if(!nearest || !triangle->coverage || std::ranges::any_of(nearest->barycentric,[](double value){return value<.06;}))continue;
			const auto want=Colour(triangle->coverage->indices,triangle->coverage->lut,triangle->uv0,{nearest->barycentric[0],nearest->barycentric[1],nearest->barycentric[2]});if(!want)continue;
			auto &score=scores[id->object];++score.samples;score.exact+=Same(*want,image.colour.data()+4*offset);
		}
		this->holes+=open;if(open>4)this->Problem(target.name,std::to_string(open)+" sampled pixels show the background inside the map");
		for(const auto &[key,score]:scores) {
			this->samples+=score.samples;this->exact+=score.exact;this->backwards+=score.backwards;if(score.samples<60)continue;
			// Close up the camera may stand inside a neighbouring building; its walls are then rightly seen from behind.
			const auto box=OriginalModels::Bounds(OriginalModels::Object(frame,key));const auto eye=ScreenPointToRay(frame.camera,{double(frame.viewport.width)/2,double(frame.viewport.height)/2},local);
			const bool inside=box && eye && eye->origin.x>box->min.x-.2f && eye->origin.x<box->max.x+.2f && eye->origin.z>box->min.z-.2f && eye->origin.z<box->max.z+.2f && eye->origin.y<box->max.y+.2f;
			const auto which=" of object kind "+std::to_string(unsigned(key.category))+" number "+std::to_string(key.authoritative_id)+Part(score.where);
			if(score.exact*100<score.samples*97)this->Problem(target.name,std::to_string(score.exact)+" of "+std::to_string(score.samples)+" colours"+which+" are those of the catalog");
			if(score.backwards*100>score.samples*8 && !inside)this->Problem(target.name,std::to_string(score.backwards)+" of "+std::to_string(score.samples)+" points"+which+" lie on a face turned away, one at "+fmt::format("{:.3f},{:.3f},{:.3f}",score.where.x,score.where.y,score.where.z));
		}
		// The ground and the ways share one batch per part of the map, so their triangles are found by their depth.
		size_t seen=0,right_colour=0,clashes=0;const auto *palette=OriginalModels::Palette(frame);OriginalNeed(palette,"world test has no palette");
		for(const auto tile:TileArea(target.tile,std::max(1,int(target.w)),std::max(1,int(target.h)))) {
			if(OriginalModels::WayStates(tile).empty())continue;
			const auto shape=OriginalModels::Tile(frame,tile);
			for(const auto &t:shape) {
				if(!t.pictured || t.picture)continue;
				// The cut end of a way on the edge of its tile stands against the neighbouring tile, which this shape does not hold.
				const auto cut=[&](float Vec3::*axis){const float at=t.at[0].*axis;return at==std::floor(at) && t.at[1].*axis==at && t.at[2].*axis==at;};if(cut(&Vec3::x) || cut(&Vec3::z))continue;
				const Vec3 centre{(t.at[0].x+t.at[1].x+t.at[2].x)/3,(t.at[0].y+t.at[1].y+t.at[2].y)/3,(t.at[0].z+t.at[1].z+t.at[2].z)/3};const auto pixel=Pixel(frame,centre);if(!pixel)continue;
				const auto logical=Backend::ToLogical(*pixel,frame.extent);const auto gui=Backend::ToDrawable(logical,*canvas);if(FindWindowFromPt(gui.x,gui.y)!=GetMainWindow())continue;
				const auto ray=ScreenPointToRay(frame.camera,{logical.x-frame.viewport.left,logical.y-frame.viewport.top},local);const auto hit=ray?Picking::RayTriangle(*ray,t.at[0],t.at[1],t.at[2]):std::nullopt;if(!hit || std::ranges::any_of(hit->barycentric,[](double value){return value<.06;}))continue;
				// Two pictures at one depth would flicker, so that is a fault of its own; one behind the other is simply hidden.
				bool hidden=false,shared=false;
				for(const auto &other:shape)if(&other!=&t)if(const auto o=Picking::RayTriangle(*ray,other.at[0],other.at[1],other.at[2])){hidden|=o->distance<hit->distance-1e-5;if(std::abs(o->distance-hit->distance)<=1e-5){const auto mine=Texel(t.uv,hit->barycentric),theirs=Texel(other.uv,o->barycentric);shared|=mine!=theirs;}}
				if(hidden)continue;
				if(shared){++clashes;continue;}
				const double point[]{hit->point.x,hit->point.y,hit->point.z,1};std::array<double,4> clip{};for(unsigned r=0;r<4;++r)for(unsigned c=0;c<4;++c)clip[r]+=frame.camera.view_projection.values[c*4+r]*point[c];
				const double depth=clip[2]/clip[3],expected=image.reverse_depth?1-depth:depth;const auto offset=size_t(pixel->y)*image.ids.width+pixel->x;if(std::abs(image.depth[offset]-expected)>2e-6)continue;
				const auto want=Colour(OriginalModels::Pack().indices,*palette,t.uv,{hit->barycentric[0],hit->barycentric[1],hit->barycentric[2]});if(!want)continue;
				++seen;right_colour+=Same(*want,image.colour.data()+4*offset);
			}
		}
		this->clashes+=clashes;if(clashes*20>seen+clashes)this->Problem(target.name,std::to_string(clashes)+" of "+std::to_string(seen+clashes)+" points of the ways have two pictures at one depth");
		this->ground+=seen;this->ground_exact+=right_colour;if(seen>=40 && right_colour*100<seen*95)this->Problem(target.name,std::to_string(right_colour)+" of "+std::to_string(seen)+" colours of the ways are those of the catalog");
		if(this->problems.size()>before)OriginalCapture(driver,("problem-"+std::to_string(unsigned(this->stage))+"-"+target.name+(this->turned?"-back.png":".png")).c_str());
	}
	/** Sum over the triangles of a target, whatever order they come in. */
	static uint64_t Shape(const OriginalModels::Frame &frame,const OriginalGalleryProbe::Target &target) {
		uint64_t sum=0;const float x0=float(TileX(target.tile)),z0=float(TileY(target.tile));
		const auto add=[&](const std::array<World3D::Vec3,3> &at,const std::array<std::array<float,2>,3> &uv) {
			uint64_t hash=1469598103934665603ULL;for(const auto &p:at)if(p.x<x0 || p.z<z0 || p.x>x0+target.w || p.z>z0+target.h)return;
			for(unsigned c=0;c<3;++c)for(const float value:{at[c].x,at[c].y,at[c].z,uv[c][0],uv[c][1]}){hash^=std::bit_cast<uint32_t>(value);hash*=1099511628211ULL;}sum+=hash^(hash>>29);
		};
		for(const auto &facet:frame.ObjectFacets())add(facet.positions,facet.uv0);
		for(const auto &mesh:OriginalModels::Meshes(frame))for(size_t face=0;face<mesh->faces.size();++face){std::array<World3D::Vec3,3> at;std::array<std::array<float,2>,3> uv;for(unsigned c=0;c<3;++c){const auto &v=mesh->vertices[mesh->indices[3*face+c]];at[c]=v.position;uv[c]=v.uv;}add(at,uv);}
		return sum;
	}
	/** Tears down everything that was built, with the game's own commands. */
	void Clear() {
		{AutoRestoreBackup company(_current_company,_local_company);std::vector<VehicleID> sold;for(const auto *v:Vehicle::Iterate())if(v->IsPrimaryVehicle())sold.push_back(v->index);for(const auto id:sold)if(auto *v=Vehicle::GetIfValid(id))delete v;}
		AutoRestoreBackup editor(_game_mode,GameMode::Editor);AutoRestoreBackup owner(_current_company,OWNER_NONE);size_t left=0;
		for(const auto &target:this->gallery.targets)for(unsigned pass=0;pass<2;++pass)for(const auto tile:TileArea(target.tile,std::max(1,int(target.w))+1,std::max(1,int(target.h))+1)) {
			if(IsTileType(tile,TileType::Clear) || IsTileType(tile,TileType::Void) || (IsTileType(tile,TileType::Water) && !IsLock(tile) && !IsShipDepot(tile)))continue;
			if(Command<Commands::LandscapeClear>::Do({DoCommandFlag::Execute,DoCommandFlag::Bankrupt},tile).Failed() && pass)++left;
			UpdateSignalsInBuffer();
		}
		std::printf("World cleared, tiles left %zu\n",left);std::fflush(stdout);
	}
	bool Tick(VideoDriver_Cocoa &driver) {
		using namespace World3D;
		if(_game_mode!=GameMode::Normal || HasModalProgress() || _switch_mode!=SwitchMode::None || !driver.world3d_landscape_runtime)return false;
		_cursor.in_window=false;_cursor.pos={0,0};
		if(const auto viewport=GetNativeStrategyViewport()) {
			AutoRestoreBackup smoothing(_settings_client.gui.world3d_camera_smoothing,false);
			auto focus=GetStrategyKeyboardFocus();focus.viewport_active=false;AdvanceStrategyNavigation(.05,false,focus,*viewport);MarkWholeScreenDirty();
		}
		auto &runtime=*driver.world3d_landscape_runtime;World3DRuntimeFrameWitness witness{};std::string error;
		if(!driver.world3d_runtime_owner->GetLastPresentWitness(witness,error) || witness.present_sequence<=this->present+1)return false;
		this->present=witness.present_sequence;
		if(this->phase==0){_settings_game.station.never_expire_airports=true;this->gallery.Build();this->started=TimerGameTick::counter;this->phase=1;return false;}
		if(this->phase==1) {
			if(TimerGameTick::counter<this->started+90)return false;
			AutoRestoreBackup company(_current_company,_local_company);Command<Commands::Pause>::Do(DoCommandFlag::Execute,PauseMode::Normal,true);this->gallery.ShowParked();CloseNonVitalWindows();World3D::Invalidate();OriginalNeed(bool(Snapshot::PublishAfterGameTick()),"world snapshot missing");this->phase=2;return false;
		}
		if(this->phase==5) {
			if(runtime.Epoch()==this->epoch)return false; // The loaded world replaces the old one completely.
			CloseNonVitalWindows();OriginalNeed(_pause_mode.Any(),"the loaded game is not paused");this->phase=2;return false;
		}
		auto target=this->gallery.targets.at(this->shot);
		if(target.vehicle!=VehicleID::Invalid())if(const auto *v=Vehicle::GetIfValid(target.vehicle)) {
			if(this->stage==Stage::Built && !this->turned)this->tiles_of[target.name]=TileXY(v->x_pos/16-1,v->y_pos/16-1);
		}
		if(const auto at=this->tiles_of.find(target.name);at!=this->tiles_of.end()){target.tile=at->second;target.w=target.h=3;}
		const auto &frame=runtime.InspectionFrame();const auto latest=Snapshot::LatestTickSnapshot();const auto stats=runtime.Statistics();
		if(!latest || frame.source!=latest || !runtime.ReadyForPresent() || stats.pending_jobs || stats.ready_batches!=stats.render_batches)return false;
		const float aspect=float(frame.extent.drawable_width)/frame.extent.drawable_height;const auto viewport=GetNativeStrategyViewport();
		if(this->phase==2) {
			const auto camera=GetStrategyCameraState(aspect);OriginalNeed(viewport && camera,"world camera missing");
			const Backend::LogicalPoint anchor{viewport->logical.left+viewport->logical.width*.5,viewport->logical.top+viewport->logical.height*.5};
			HandleStrategyPointer(StrategyPointerAction::RotateBegin,anchor,*viewport,{Backend::PointerConsumer::World});
			HandleStrategyPointer(StrategyPointerAction::Drag,{anchor.x-4*((this->turned?225.:45.)-camera->yaw),anchor.y-4*(35-camera->pitch)},*viewport,{Backend::PointerConsumer::World});HandleStrategyPointer(StrategyPointerAction::End,anchor,*viewport,{Backend::PointerConsumer::World});
			const Vec3 at{TileX(target.tile)+target.w/2,TileHeight(target.tile)*World3D::Coordinate::HEIGHT_SCALE,TileY(target.tile)+target.h/2};const float size=std::max({target.w,target.h,1.6f})*.75f;
			OriginalNeed(CenterOnSelectionBounds(Bounds3{{at.x-size/2,at.y,at.z-size/2},{at.x+size/2,at.y+.3f+target.extra,at.z+size/2}},aspect),"world framing rejected");this->phase=3;this->drained=false;return false;
		}
		const auto camera=viewport?GetStrategyFrameCamera(*viewport):std::nullopt;if(!camera || camera->matrices.view_projection.values!=frame.camera.view_projection.values)return false;
		if(this->stage==Stage::Built || (this->stage==Stage::Cleared && this->shot%4==0)) {
			if(!this->drained){OriginalNeed(bool(driver.world3d_runtime_owner->WaitIdle()),"world fence drain failed");this->drained=true;return false;}
			this->CheckPicture(driver,target);
		}
		this->CheckGhosts(frame,target.name);
		if(!this->turned) {
			this->CheckMap(frame,target);
			if(this->stage==Stage::Built)OriginalModels::CheckFlickers(frame,target.name);
			if(this->stage==Stage::Built)this->shapes.push_back(Shape(frame,target));
			else if(this->stage==Stage::Loaded && this->shapes.at(this->shot)!=Shape(frame,target))this->Problem(target.name,"looks different after saving and loading");
		}
		this->phase=2;
		const bool plain=target.vehicle!=VehicleID::Invalid() || target.name=="trees" || target.name=="town" || target.name=="fields" || target.name=="rocks" || target.name=="coast" || target.name=="canal" || target.name=="buoy";
		if(this->stage==Stage::Built && !this->turned && !plain){this->turned=true;return false;}
		this->turned=false;if(++this->shot<this->gallery.targets.size())return false;
		this->shot=0;
		std::printf("World stage %u targets=%zu tiles=%zu structures=%zu ways=%zu bridges=%zu vehicles=%zu trees=%zu objectColours=%zu/%zu backwards=%zu wayColours=%zu/%zu clashes=%zu holes=%zu problems=%zu\n",unsigned(this->stage),this->gallery.targets.size(),this->tiles,this->structures,this->ways,this->bridges,this->vehicles,this->trees,this->exact,this->samples,this->backwards,this->ground_exact,this->ground,this->clashes,this->holes,this->problems.size());std::fflush(stdout);
		if(this->stage==Stage::Built) {
			OriginalNeed(this->structures>20 && this->ways>20 && this->bridges>30 && this->vehicles && this->trees && this->samples>10000 && this->ground>300,"the world test saw too little");
			const auto file=std::string(std::getenv("TMPDIR"))+"/world.sav";OriginalNeed(SaveOrLoad(file,SaveLoadOperation::Save,DetailedFileType::GameFile,Subdirectory::None,false)==SaveLoadResult::Ok,"the world cannot be saved");
			_file_to_saveload.name=file;_file_to_saveload.file_op=SaveLoadOperation::Load;_file_to_saveload.ftype={AbstractFileType::Savegame,DetailedFileType::GameFile};
			this->epoch=runtime.Epoch();_switch_mode=SwitchMode::LoadGame;this->stage=Stage::Loaded;this->phase=5;return false;
		}
		if(this->stage==Stage::Loaded){this->Clear();OriginalNeed(bool(Snapshot::PublishAfterGameTick()),"cleared snapshot missing");this->stage=Stage::Cleared;return false;}
		OriginalNeed(this->problems.empty(),std::to_string(this->problems.size())+" problems, the first: "+(this->problems.empty()?std::string{}:*this->problems.begin()));return true;
	}
};
void OriginalWorldTest(unsigned climate) {
	using namespace World3D;const char *scratch=std::getenv("TMPDIR"),*visual=std::getenv("OPENTTD_V2_VISUAL_CAPTURE");REQUIRE(scratch);REQUIRE((visual && std::string_view(visual)=="1"));
	std::ofstream(std::string(scratch)+"/world.cfg")<<"[game_creation]\nlandscape = "<<std::array{"temperate","arctic","tropic","toyland"}.at(climate)<<"\nmap_x = 8\nmap_y = 8\nstarting_year = "<<2060<<"\n[difficulty]\nterrain_type = 0\nquantity_sea_lakes = 1\nnumber_towns = 0\nindustry_density = 1\n";
	const std::vector<std::string> values{NSBundle.mainBundle.executablePath.fileSystemRepresentation,"-x","-Q","-c",std::string(scratch)+"/world.cfg","-r","800x600","-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null","-I","OpenGFX","-S","NoSound","-M","NoMusic","-g","-G","42"};std::vector<std::string_view> args(values.begin(),values.end());
	std::atomic<bool> done{false},queued{false},complete{false};std::string error;OriginalWorldProbe probe;
	const auto fail=[&](std::string why){error=std::move(why);std::printf("World failure: %s\n",error.c_str());std::fflush(stdout);_exit_game=true;};
	std::thread observer([&] {
		const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(280);
		while(!done) {
			auto *video=VideoDriver::GetInstance();
			if(video && !queued.exchange(true))video->QueueOnMainThread([&] {
				try {
					auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());OriginalNeed(Frontend::ProcessRenderGuard().OriginalGuiEnabled(),"the original windows are missing");OriginalNeed(GetLastRendererFailure().empty(),"the 3D view stopped: "+GetLastRendererFailure());
					if(probe.Tick(driver)){complete=true;_exit_game=true;}
				} catch(const std::exception &e) {if(error.empty())fail(e.what());}
				queued=false;
			});
			if(std::chrono::steady_clock::now()>deadline){if(video)video->QueueOnMainThread([&]{if(error.empty())fail("time limit in phase "+std::to_string(probe.phase)+" target "+std::to_string(probe.shot));});return;}
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		}
	});
	const auto result=openttd_main(args);done=true;observer.join();INFO(error);CHECK(result==0);REQUIRE(error.empty());REQUIRE(complete);
	const auto trace=Frontend::ProcessRenderGuard().Trace();CHECK(trace.classic[0]==0);CHECK(trace.classic[1]>0);CHECK(trace.classic[2]>0);CHECK(Frontend::ProcessRenderGuard().ValidateNativeRun());
}
}
