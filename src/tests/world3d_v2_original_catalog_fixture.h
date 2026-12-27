/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/* Approved catalog models in the running game: pictures from four sides, exact colours, clicks. No physical focus. */
#include "../industry_cmd.h"
#include "../industry_map.h"
#include "../rail_cmd.h"
#include "../rail_map.h"
#include "../signal_func.h"
#include "../town_cmd.h"
#include "../town_map.h"
#include "../vehicle_base.h"
#include "../vehicle_cmd.h"
#include "../engine_base.h"
#include "../company_cmd.h"
#include "../palette_func.h"
#include <map>
#include <set>
namespace {
struct OriginalCatalogProbe {
	struct Target {std::string name;World3D::RenderObjectKey key;WindowClass window;uint32_t id;size_t triangles;float size;};
	unsigned phase=0;
	size_t shot=0;
	bool drained=false,recoloured=false;
	uint64_t present=0;
	std::chrono::steady_clock::time_point reported{};
	TileIndex house,depot;
	IndustryID wells=IndustryID::Invalid();
	VehicleID train=VehicleID::Invalid();
	std::vector<Target> targets;
	std::map<std::string,std::set<std::array<uint8_t,3>>> company_colours;

	static bool Free(TileIndex tile) {return IsValidTile(tile) && IsTileType(tile,TileType::Clear) && GetTileSlope(tile)==SLOPE_FLAT;}
	void Build() {
		using namespace World3D;
		CloseNonVitalWindows();ResetObjectToPlace();
		Company::Get(_local_company)->money=10000000;
		{
			AutoRestoreBackup editor(_game_mode,GameMode::Editor);AutoRestoreBackup neutral(_current_company,OWNER_NONE);
			AutoRestoreBackup finished(_settings_game.economy.place_houses,PlaceHouses::AllowedConstructed);
			for(uint32_t y=6;y+6<Map::SizeY() && this->house==TileIndex{};++y)for(uint32_t x=6;x+6<Map::SizeX();++x) {
				const auto tile=TileXY(x,y);if(!Free(tile) || Command<Commands::PlaceHouse>::Do({},tile,HouseID{2},true,false).Failed())continue;
				OriginalNeed(Command<Commands::PlaceHouse>::Do(DoCommandFlag::Execute,tile,HouseID{2},true,false).Succeeded(),"catalog house build failed");this->house=tile;break;
			}
			OriginalNeed(this->house!=TileIndex{} && GetHouseType(this->house)==HouseID{2} && GetHouseBuildingStage(this->house)==3,"no finished catalog house");
			for(uint32_t y=6;y+8<Map::SizeY() && this->wells==IndustryID::Invalid();++y)for(uint32_t x=6;x+8<Map::SizeX();++x) {
				const auto tile=TileXY(x,y);if(!Free(tile) || Command<Commands::BuildIndustry>::Do({},tile,IndustryType{11},0,true,1).Failed())continue;
				if(Command<Commands::BuildIndustry>::Do(DoCommandFlag::Execute,tile,IndustryType{11},0,true,1).Failed())continue;
				for(const auto *industry:Industry::Iterate())if(industry->type==IndustryType{11})this->wells=industry->index;
				break;
			}
			OriginalNeed(this->wells!=IndustryID::Invalid(),"no legal site for oil wells");
			for(const auto tile:Industry::Get(this->wells)->location)if(IsTileType(tile,TileType::Industry) && GetIndustryIndex(tile)==this->wells)SetIndustryCompleted(tile);
		}
		AutoRestoreBackup company(_current_company,_local_company);
		constexpr uint32_t TRACK=9;
		for(uint32_t y=4;y+4<Map::SizeY() && this->depot==TileIndex{};++y)for(uint32_t x=4;x+TRACK+4<Map::SizeX();++x) {
			bool free=true;for(uint32_t i=0;i<=TRACK && free;++i)free=Free(TileXY(x+i,y)) && TileHeight(TileXY(x+i,y))==TileHeight(TileXY(x,y));
			if(!free)continue;
			OriginalNeed(Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute,TileXY(x,y),RAILTYPE_RAIL,DiagDirection::SW).Succeeded(),"catalog depot build failed");this->depot=TileXY(x,y);
			for(uint32_t i=1;i<=TRACK;++i)OriginalNeed(Command<Commands::BuildRail>::Do(DoCommandFlag::Execute,TileXY(x+i,y),RAILTYPE_RAIL,Track::X,false).Succeeded(),"catalog track build failed");
			break;
		}
		OriginalNeed(this->depot!=TileIndex{},"no flat strip for the locomotive");
		Engine::Get(EngineID{0})->company_avail.Set(_local_company);
		const auto built=Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute,this->depot,EngineID{0},false,INVALID_CARGO,ClientID::Invalid);
		OriginalNeed(std::get<0>(built).Succeeded(),"Kirby Paul Tank cannot be bought");this->train=std::get<1>(built);
		OriginalNeed(Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute,this->train,false).Succeeded(),"locomotive does not start");
		UpdateSignalsInBuffer(); // The posted command would do this; Do() leaves it to the caller.
		Command<Commands::Pause>::Do(DoCommandFlag::Execute,PauseMode::Normal,false);
	}
	void Stop() {
		using namespace World3D;
		AutoRestoreBackup company(_current_company,_local_company);
		OriginalNeed(Command<Commands::Pause>::Do(DoCommandFlag::Execute,PauseMode::Normal,true).Succeeded(),"catalog pause failed");
		// Show every pumping frame at once.
		unsigned frame=0;for(const auto tile:Industry::Get(this->wells)->location)if(IsTileType(tile,TileType::Industry) && GetIndustryIndex(tile)==this->wells)SetAnimationFrame(tile,uint8_t(frame++&3));
		World3D::Invalidate();OriginalNeed(bool(Snapshot::PublishAfterGameTick()),"catalog snapshot missing");
		const auto key=[](RenderObjectCategory category,uint32_t id){const auto out=Snapshot::CurrentSourceKey(category,id);OriginalNeed(out.IsValid(),"catalog identity missing");return out;};
		size_t tiles=0;for(const auto tile:Industry::Get(this->wells)->location)tiles+=IsTileType(tile,TileType::Industry) && GetIndustryIndex(tile)==this->wells;
		this->targets={
			{"house",key(RenderObjectCategory::House,this->house.base()),WindowClass::TownView,GetTownIndex(this->house).base(),256,1},
			{"wells",key(RenderObjectCategory::Industry,this->wells.base()),WindowClass::IndustryView,this->wells.base(),230*tiles,2.2f},
			{"locomotive",key(RenderObjectCategory::Vehicle,this->train.base()),WindowClass::VehicleView,this->train.base(),764,.45f},
			{"locomotive-red",key(RenderObjectCategory::Vehicle,this->train.base()),WindowClass::VehicleView,this->train.base(),764,.45f},
		};
	}
	World3D::Bounds3 Frame(const Target &target) const {
		using namespace World3D;Vec3 at{};
		if(target.key.category==RenderObjectCategory::Vehicle){const auto *v=Vehicle::Get(this->train);at={v->x_pos/16.f,v->z_pos/8.f*World3D::Coordinate::HEIGHT_SCALE,v->y_pos/16.f};}
		else {
			const auto tile=target.key.category==RenderObjectCategory::House?this->house:Industry::Get(this->wells)->location.tile;const auto area=target.key.category==RenderObjectCategory::House?TileArea(tile,1,1):Industry::Get(this->wells)->location;
			at={TileX(tile)+area.w*.5f,TileHeight(tile)*World3D::Coordinate::HEIGHT_SCALE,TileY(tile)+area.h*.5f};
		}
		return {{at.x-target.size*.5f,at.y,at.z-target.size*.5f},{at.x+target.size*.5f,at.y+std::min(1.f,target.size*.5f),at.z+target.size*.5f}};
	}
	bool Tick(VideoDriver_Cocoa &driver) {
		using namespace World3D;
		if(_game_mode!=GameMode::Normal || HasModalProgress() || !driver.world3d_landscape_runtime)return false;
		_cursor.in_window=false;_cursor.pos={0,0};
		if(const auto viewport=GetNativeStrategyViewport()) {
			AutoRestoreBackup smoothing(_settings_client.gui.world3d_camera_smoothing,false);
			auto focus=GetStrategyKeyboardFocus();focus.viewport_active=false;
			OriginalNeed(AdvanceStrategyNavigation(.05,false,focus,*viewport)>0,"catalog camera clock rejected");MarkWholeScreenDirty();
		}
		auto &runtime=*driver.world3d_landscape_runtime;World3DRuntimeFrameWitness witness{};std::string error;
		OriginalNeed(driver.world3d_runtime_owner->GetLastPresentWitness(witness,error),error);
		if(const auto now=std::chrono::steady_clock::now();now-this->reported>std::chrono::seconds(2)) {
			this->reported=now;const auto stats=runtime.Statistics();const auto *v=this->train==VehicleID::Invalid()?nullptr:Vehicle::Get(this->train);
			std::printf("Catalog phase=%u shot=%zu present=%llu paused=%u tick=%llu ready=%d pending=%zu batches=%zu/%zu train=%d,%d speed=%u\n",this->phase,this->shot,(unsigned long long)witness.present_sequence,unsigned(_pause_mode.base()),(unsigned long long)TimerGameTick::counter,int(runtime.ReadyForPresent()),size_t(stats.pending_jobs),size_t(stats.ready_batches),size_t(stats.render_batches),v?v->x_pos:0,v?v->y_pos:0,v?unsigned(v->cur_speed):0);std::fflush(stdout);
		}
		if(witness.present_sequence<=this->present+1)return false;
		if(this->phase==0){_settings_client.gui.world3d_shadows=0;this->Build();this->phase=1;this->present=witness.present_sequence;return false;}
		if(this->phase==1) {
			const auto *v=Vehicle::Get(this->train);if(int(TileX(v->tile))-int(TileX(this->depot))<4)return false;
			this->Stop();this->phase=2;this->present=witness.present_sequence;return false;
		}
		if(this->phase==4) {
			OriginalCapture(driver,("catalog-"+this->targets.at(this->shot/4).name+"-window.png").c_str());CloseNonVitalWindows();
			return this->Next(witness.present_sequence);
		}
		const auto &target=this->targets.at(this->shot/4);const unsigned yaw=90*unsigned(this->shot%4)+45;
		const auto &frame=runtime.InspectionFrame();const auto latest=Snapshot::LatestTickSnapshot();const auto stats=runtime.Statistics();
		if(target.name=="locomotive-red" && !this->recoloured) {
			AutoRestoreBackup company(_current_company,_local_company);
			OriginalNeed(Command<Commands::SetCompanyColour>::Do(DoCommandFlag::Execute,LiveryScheme::Default,true,Company::Get(_local_company)->colour==Colours::Red?Colours::Green:Colours::Red).Succeeded(),"company colour does not change");
			CloseNonVitalWindows();World3D::Invalidate();OriginalNeed(bool(Snapshot::PublishAfterGameTick()),"recoloured snapshot missing");this->recoloured=true;this->present=witness.present_sequence;return false;
		}
		if(!latest || frame.source!=latest || !runtime.ReadyForPresent() || stats.pending_jobs || stats.ready_batches!=stats.render_batches)return false;
		if(this->phase==2) {
			const auto viewport=GetNativeStrategyViewport();const float aspect=float(frame.extent.drawable_width)/frame.extent.drawable_height;const auto camera=GetStrategyCameraState(aspect);OriginalNeed(viewport && camera,"catalog camera missing");
			const Backend::LogicalPoint anchor{viewport->logical.left+viewport->logical.width*.5,viewport->logical.top+viewport->logical.height*.5};
			OriginalNeed(HandleStrategyPointer(StrategyPointerAction::RotateBegin,anchor,*viewport,{Backend::PointerConsumer::World}),"catalog rotation rejected");
			OriginalNeed(HandleStrategyPointer(StrategyPointerAction::Drag,{anchor.x-4*(yaw-camera->yaw),anchor.y-4*(30-camera->pitch)},*viewport,{Backend::PointerConsumer::World}),"catalog yaw rejected");HandleStrategyPointer(StrategyPointerAction::End,anchor,*viewport,{Backend::PointerConsumer::World});
			OriginalNeed(CenterOnSelectionBounds(this->Frame(target),aspect),"catalog framing rejected");this->phase=3;this->drained=false;this->present=witness.present_sequence;return false;
		}
		const auto viewport=GetNativeStrategyViewport();const auto camera=viewport?GetStrategyFrameCamera(*viewport):std::nullopt;
		if(!camera || camera->matrices.view_projection.values!=frame.camera.view_projection.values)return false;
		if(!this->drained){OriginalNeed(bool(driver.world3d_runtime_owner->WaitIdle()),"catalog fence drain failed");this->drained=true;this->present=witness.present_sequence;return false;}

		std::vector<const Picking::InspectionFacet *> body;for(const auto &facet:frame.ObjectFacets())if(facet.render_key==target.key){OriginalNeed(facet.key==target.key && facet.coverage,target.name+" is not drawn from the catalog");body.push_back(&facet);}
		OriginalNeed(body.size()==target.triangles,target.name+" draws "+std::to_string(body.size())+" triangles instead of "+std::to_string(target.triangles));
		World3DVisualCapture capture;OriginalNeed(driver.world3d_runtime_owner->CaptureVisual(capture,error),error);
		const auto canvas=Backend::GuiCanvasCoordinates(frame.extent,_screen.width,_screen.height);OriginalNeed(bool(canvas),"catalog GUI canvas missing");
		const auto device=Backend::ToDrawableRect(frame.viewport,frame.extent);const Backend::SurfaceExtent local{uint32_t(frame.viewport.width),uint32_t(frame.viewport.height),uint32_t(device.width),uint32_t(device.height)};
		size_t pixels=0,samples=0,exact=0,picked=0;std::set<std::array<uint8_t,3>> colours;std::optional<Point> click;int worst=0;
		for(uint32_t y=0;y<capture.ids.height;++y)for(uint32_t x=0;x<capture.ids.width;++x) {
			const size_t offset=size_t(y)*capture.ids.width+x;const auto *rgb=capture.ids.rgba.data()+4*offset;const auto id=capture.ids.table.Decode({rgb[0],rgb[1],rgb[2]});if(!id || id->object!=target.key)continue;
			++pixels;if(x%2 || y%2)continue;
			const Backend::DrawablePoint pixel{int(x),int(y)};const auto logical=Backend::ToLogical(pixel,frame.extent);const auto gui=Backend::ToDrawable(logical,*canvas);if(FindWindowFromPt(gui.x,gui.y)!=GetMainWindow())continue;
			const auto ray=ScreenPointToRay(frame.camera,{logical.x-frame.viewport.left,logical.y-frame.viewport.top},local);OriginalNeed(bool(ray),"catalog sample ray rejected");
			std::optional<Picking::TriangleRayHit> nearest;const Picking::InspectionFacet *triangle=nullptr;
			for(const auto *facet:body){const auto hit=Picking::RayTriangle(*ray,facet->positions[0],facet->positions[1],facet->positions[2]);if(hit && (!nearest || hit->distance<nearest->distance)){nearest=hit;triangle=facet;}}
			if(!nearest || std::ranges::any_of(nearest->barycentric,[](double value){return value<.06;}))continue;
			const auto &map=triangle->coverage->indices;std::array<double,2> texel{};for(unsigned axis=0;axis<2;++axis){for(unsigned c=0;c<3;++c)texel[axis]+=nearest->barycentric[c]*triangle->uv0[c][axis];texel[axis]*=axis?map.height:map.width;}
			// Half a screen pixel from the edge of a texture pixel both neighbours are right.
			if(std::ranges::any_of(texel,[](double value){const double part=value-std::floor(value);return part<.15 || part>.85;}))continue;
			const auto index=map.bytes[size_t(texel[1])*map.width+size_t(texel[0])];const auto *want=triangle->coverage->lut.rgba.data()+4*index;const auto *shown=capture.colour.data()+4*offset;
			int difference=0;for(unsigned c=0;c<3;++c)difference=std::max(difference,std::abs(int(want[c])-int(shown[c])));
			++samples;exact+=difference<=2;worst=std::max(worst,difference);colours.insert({shown[0],shown[1],shown[2]});
			if(index>=198 && index<=205)this->company_colours[target.name].insert({shown[0],shown[1],shown[2]});
			if(samples%16==1) {const auto hit=runtime.PickScene(pixel,frame.extent,_screen.width,_screen.height,frame.generation,latest);if(hit && hit->key==target.key){++picked;if(!click)click=Point{gui.x,gui.y};}}
		}
		std::printf("Catalog %s yaw=%u triangles=%zu pixels=%zu samples=%zu exactColour=%zu worst=%d colours=%zu picked=%zu\n",target.name.c_str(),yaw,body.size(),pixels,samples,exact,worst,colours.size(),picked);std::fflush(stdout);
		OriginalCapture(driver,("catalog-"+target.name+"-yaw-"+std::to_string(yaw)+".png").c_str());
		OriginalNeed(samples>=50 && picked && click,target.name+" cannot be seen or picked");
		OriginalNeed(exact*100>=samples*97,target.name+" colours differ from the catalog");
		if(this->shot%4==0) {
			OriginalClick(driver,*click);OriginalNeed(FindWindowById(target.window,target.id)!=nullptr,target.name+" click opened no window");
			this->phase=4;this->present=witness.present_sequence;return false; // The next frame shows the window.
		}
		return this->Next(witness.present_sequence);
	}
	bool Next(uint64_t shown) {
		this->phase=2;this->present=shown;if(++this->shot<4*this->targets.size())return false;
		OriginalNeed(this->company_colours.at("locomotive").size()>=3 && this->company_colours.at("locomotive")!=this->company_colours.at("locomotive-red"),"locomotive ignores the company colour");
		return true;
	}
};
}
