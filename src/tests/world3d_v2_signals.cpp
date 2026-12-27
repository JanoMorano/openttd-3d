/* OpenTTD-3D, GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/signal_presenter.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/snapshot/content_hash.h"
#include "world3d_v2_info_fixture.h"
#include "../rail_gui.h"
#include "../widgets/rail_widget.h"
#include "../window_gui.h"
#include "../window_func.h"
#include "../tilehighlight_func.h"
#include "../viewport_func.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../rail_map.h"
#include "../clear_map.h"
#include "../void_map.h"
#include "../world3d/snapshot/openttd_world_source.h"
#include "../rail.h"
#include "../landscape.h"
#include "../landscape_cmd.h"
#include "../terraform_cmd.h"
#include "../command_func.h"
#include "../world3d/frontend/rail_presenter.h"
#include "../world3d/landscape/terrain_mesher.h"
#include "../road_map.h"
#include "../town.h"
#include "../core/pool_type.hpp"
using namespace World3D;
namespace {
class DeviceSource final:public Snapshot::WorldSource {
public:
	Snapshot::DeviceRecord device{{RenderObjectCategory::Tile,0,1},0,0};
	uint8_t track=0;
	uint64_t Revision() const override{return 1;}
	uint32_t Width() const override{return 1;}uint32_t Height() const override{return 1;}
	Snapshot::EntitySnapshot ReadEntities() const override{return {};}
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress) const override {
		Snapshot::ChunkSnapshot out;Snapshot::TerrainRecord t{device.key,0,0};t.tile_class=Snapshot::TileClass::Railway;t.base_height=4;
		Snapshot::InfrastructureRecord f{device.key,0,0};f.rail_bits=1<<track;f.rail_type=0;
		out.terrain.push_back(t);out.infrastructure.push_back(f);out.devices.push_back(device);return out;
	}
};
Frontend::DevicePalette DeviceColours(){Frontend::DevicePalette p;for(auto &c:p)c={.3f,.4f,.5f,1};p[1]={.8f,.2f,.1f,1};return p;}
auto DeviceRoot(const DeviceSource &s,bool right=false){Snapshot::SnapshotBuilder b;Snapshot::PresentationState p;p.signals_right=right;p.show_reservations=true;return std::make_shared<Snapshot::WorldSnapshot>(*b.BuildAfterTick(s,{},{},p,1));}
}
TEST_CASE("W42-003 signal state type variant direction and side stay distinct solid devices")
{
	// Literal native DrawSignals bit order, not computed with the presenter.
	const std::array<std::array<unsigned,2>,6> bits{{{3,2},{3,2},{3,2},{1,0},{2,3},{0,1}}};
	const std::array<std::array<unsigned,2>,6> pos{{{8,9},{10,11},{4,5},{6,7},{0,1},{2,3}}};
	const std::array<std::array<float,2>,12> left{{{8,5},{14,1},{1,14},{9,11},{1,0},{3,10},{11,4},{14,14},{11,3},{4,13},{3,4},{11,13}}};
	for(uint8_t track=0;track<6;++track)for(unsigned type=0;type<6;++type)for(unsigned variant=0;variant<2;++variant)for(unsigned direction=0;direction<2;++direction)for(bool green:{false,true}) {
		DeviceSource s;s.track=track;s.device.signal_bits=1<<bits[track][direction];s.device.signal_states=green?s.device.signal_bits:0;
		s.device.signal_types=type<<(3*track);s.device.signal_variants=variant<<track;
		const auto parts=Frontend::BuildVoxelDevices(*DeviceRoot(s),DeviceColours(),0);REQUIRE(parts);REQUIRE_FALSE(parts->empty());
		const auto &post=parts->front().instance;CHECK(post.object_id==s.device.key);
		CHECK(post.transform[3]==Approx(left[pos[track][direction]][0]/16));CHECK(post.transform[11]==Approx(left[pos[track][direction]][1]/16));
		CHECK(post.transform[7]==Approx(1));CHECK(post.transform[5]>.25f);
		for(const auto &p:*parts){CHECK(p.key==s.device.key);for(float v:p.instance.transform)CHECK(std::isfinite(v));}
		const auto lamp=std::ranges::find(*parts,uint16_t(track*32+direction*16+2),&Frontend::SignalPart::slot);REQUIRE(lamp!=parts->end());
		CHECK((lamp->instance.colour[1]>lamp->instance.colour[0])==green);
		const auto other=Frontend::BuildVoxelDevices(*DeviceRoot(s,true),DeviceColours(),0);REQUIRE(other);REQUIRE_FALSE(other->empty());
		CHECK((other->front().instance.transform[3]!=post.transform[3] || other->front().instance.transform[11]!=post.transform[11]));
	}
}
TEST_CASE("W42-003 signal type plates semaphore arms and warning lamps expose native aspects")
{
	std::set<std::pair<float,float>> markers;
	for(unsigned type=0;type<6;++type){DeviceSource s;s.device.signal_bits=8;s.device.signal_types=type;const auto p=Frontend::BuildVoxelDevices(*DeviceRoot(s),DeviceColours(),0);REQUIRE(p);const auto plate=std::ranges::find(*p,uint16_t(3),&Frontend::SignalPart::slot);REQUIRE(plate!=p->end());markers.emplace(plate->instance.transform[0],plate->instance.transform[5]);}
	CHECK(markers.size()==6);
	DeviceSource s;s.device.signal_bits=8;s.device.signal_variants=1;const auto red=Frontend::BuildVoxelDevices(*DeviceRoot(s),DeviceColours(),0);s.device.signal_states=8;const auto green=Frontend::BuildVoxelDevices(*DeviceRoot(s),DeviceColours(),0);REQUIRE(red);REQUIRE(green);
	const auto a=std::ranges::find(*red,uint16_t(4),&Frontend::SignalPart::slot),b=std::ranges::find(*green,uint16_t(4),&Frontend::SignalPart::slot);REQUIRE(a!=red->end());REQUIRE(b!=green->end());CHECK(a->instance.transform!=b->instance.transform);
	s.device.signal_bits=0;s.device.crossing=true;s.device.crossing_barred=true;
	const auto on=Frontend::BuildVoxelDevices(*DeviceRoot(s),DeviceColours(),0),off=Frontend::BuildVoxelDevices(*DeviceRoot(s),DeviceColours(),500);REQUIRE(on);REQUIRE(off);REQUIRE(on->size()==2);REQUIRE(off->size()==2);CHECK(on->front().instance.colour!=off->front().instance.colour);
}
TEST_CASE("W42-003 every new device scalar contributes to hash")
{
	Snapshot::DeviceRecord d;const auto base=Snapshot::HashRecords(std::vector{d});
	for(unsigned field=0;field<4;++field){auto n=d;if(field==0)n.signal_types=1;if(field==1)n.signal_variants=1;if(field==2)n.reservations=1;if(field==3)n.owner=0;CHECK(Snapshot::HashRecords(std::vector{n})!=base);}
}
TEST_CASE("W42-003 recolour reservation and aspect streams retain one GPU mesh and remove ghosts")
{
	DeviceSource s;s.device.signal_bits=8;s.device.owner=2;
	auto first=DeviceRoot(s);Snapshot::PresentationState prefs;prefs.show_reservations=true;prefs.companies.push_back({2,0,{}});first->presentation=std::make_shared<const Snapshot::PresentationState>(prefs);
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));Frontend::SignalPresenter presenter(backend);
	REQUIRE(presenter.Update(*first,DeviceColours(),0));REQUIRE(presenter.Mesh());REQUIRE_FALSE(presenter.View().empty());const auto mesh=presenter.Mesh();const auto mesh_count=backend.Meshes()->LiveCount();
	s.device.signal_states=8;s.device.reservations=1;auto next=DeviceRoot(s);next->revision=2;prefs.companies[0].colour=1;next->presentation=std::make_shared<const Snapshot::PresentationState>(prefs);
	REQUIRE(presenter.Update(*next,DeviceColours(),250));CHECK(presenter.Mesh()==mesh);CHECK(backend.Meshes()->LiveCount()==mesh_count);CHECK(presenter.View().size()>5);
	bool company=false;for(const auto &p:presenter.View())if(p.instance.colour==DeviceColours()[1])company=true;CHECK(company);
	s.device.signal_bits=0;s.device.reservations=0;auto empty=DeviceRoot(s);empty->revision=3;REQUIRE(presenter.Update(*empty,DeviceColours(),500));CHECK(presenter.View().empty());CHECK(backend.Instances()->LiveCount()==0);
	CHECK_FALSE(presenter.Update(*first,DeviceColours(),0));REQUIRE(presenter.Clear());CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);REQUIRE(backend.Shutdown());
}
TEST_CASE("W44-010 quiet devices reuse owned inputs and preserve native animation and invalidation")
{
	DeviceSource source;source.device.signal_bits=8;source.device.owner=2;source.device.reservations=1;
	auto root=DeviceRoot(source);auto palette=DeviceColours();
	auto prefs=std::make_shared<Snapshot::PresentationState>(*root->presentation);prefs->companies.push_back({2,0,{}});root->presentation=prefs;
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));Frontend::SignalPresenter presenter(backend);
	const auto check=[&](uint64_t time){
		const auto expected=Frontend::BuildVoxelDevices(*root,palette,time);REQUIRE(expected);REQUIRE(presenter.Update(*root,palette,time));
		REQUIRE(presenter.View().size()==expected->size());
		for(size_t i=0;i<expected->size();++i){const auto &actual=presenter.View()[i],&part=(*expected)[i];CHECK(actual.key==part.key);CHECK(actual.slot==part.slot);CHECK(actual.instance.object_id==part.instance.object_id);CHECK(actual.instance.transform==part.instance.transform);CHECK(actual.instance.colour==part.instance.colour);CHECK(actual.instance.company_colour==part.instance.company_colour);}
	};
	check(0);CHECK(presenter.BuildCount()==1);const auto mesh=presenter.Mesh();
	check(499);check(500);check(1001);CHECK(presenter.BuildCount()==1);CHECK(presenter.Mesh()==mesh);
	// The wrapper may die; the immutable dependency owners remain retained.
	std::weak_ptr<const Snapshot::ChunkDomainsMap> owned_chunks=root->chunks;
	auto copy=std::make_shared<Snapshot::WorldSnapshot>(*root);root.reset();REQUIRE_FALSE(owned_chunks.expired());root=std::move(copy);check(1500);CHECK(presenter.BuildCount()==1);
	const auto changed=[&](uint64_t time){const auto before=presenter.BuildCount();check(time);CHECK(presenter.BuildCount()==before+1);};
	SECTION("source aspect reservation and replacement") {
		source.device.signal_states=8;source.device.reservations=2;root=DeviceRoot(source);changed(1500);
		root->chunks=std::make_shared<const Snapshot::ChunkDomainsMap>(*root->chunks);changed(1500);
		++root->revision;changed(1500);
		++root->width;changed(1500);++root->height;changed(1500);
		++root->world_epoch;changed(1500);
	}
	SECTION("presentation and palette") {
		prefs=std::make_shared<Snapshot::PresentationState>(*root->presentation);prefs->companies[0].colour=1;root->presentation=prefs;changed(1500);
		palette[1]={.1f,.8f,.2f,1};changed(1500);
		prefs=std::make_shared<Snapshot::PresentationState>(*root->presentation);prefs->show_reservations=false;prefs->signals_right=true;root->presentation=prefs;changed(1500);
	}
	SECTION("crossing blink phase and unbarred reuse") {
		source.device.signal_bits=0;source.device.reservations=0;source.device.crossing=true;source.device.crossing_barred=true;root=DeviceRoot(source);changed(0);
		const auto before=presenter.BuildCount();check(499);CHECK(presenter.BuildCount()==before);changed(500);check(999);CHECK(presenter.BuildCount()==before+1);changed(1000);
		source.device.crossing_barred=false;root=DeviceRoot(source);changed(1000);const auto steady=presenter.BuildCount();check(1500);CHECK(presenter.BuildCount()==steady);
	}
	SECTION("clear drops cached ownership and rebuilds") {
		const auto before=presenter.BuildCount();REQUIRE(presenter.Clear());CHECK(presenter.View().empty());check(1500);CHECK(presenter.BuildCount()==before+1);
		owned_chunks=root->chunks;root.reset();REQUIRE_FALSE(owned_chunks.expired());REQUIRE(presenter.Clear());CHECK(owned_chunks.expired());
	}
	SECTION("empty device stream also reuses") {
		source.device.signal_bits=0;source.device.reservations=0;root=DeviceRoot(source);changed(1500);CHECK(presenter.View().empty());
		const auto before=presenter.BuildCount();check(2000);CHECK(presenter.BuildCount()==before);CHECK(backend.Instances()->LiveCount()==0);
	}
	REQUIRE(presenter.Clear());REQUIRE(backend.Shutdown());
}
TEST_CASE("W44-010 quiet device reuse still rejects thread lifecycle and invalid snapshot failures")
{
	DeviceSource source;source.device.signal_bits=8;auto root=DeviceRoot(source);const auto palette=DeviceColours();
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));Frontend::SignalPresenter presenter(backend);REQUIRE(presenter.Update(*root,palette,0));
	bool accepted=true;std::thread wrong([&]{accepted=bool(presenter.Update(*root,palette,0));});wrong.join();CHECK_FALSE(accepted);
	const auto before=presenter.BuildCount();REQUIRE(backend.Suspend());CHECK_FALSE(presenter.Update(*root,palette,0));REQUIRE(backend.Resume());REQUIRE(presenter.Update(*root,palette,0));CHECK(presenter.BuildCount()==before);
	auto invalid=*root;invalid.schema_version=0;CHECK_FALSE(presenter.Update(invalid,palette,0));invalid=*root;invalid.revision=0;CHECK_FALSE(presenter.Update(invalid,palette,0));
	invalid=*root;invalid.chunks.reset();CHECK_FALSE(presenter.Update(invalid,palette,0));invalid=*root;invalid.presentation.reset();CHECK_FALSE(presenter.Update(invalid,palette,0));
	REQUIRE(presenter.Clear());REQUIRE(backend.Shutdown());CHECK_FALSE(presenter.Update(*root,palette,0));
}
TEST_CASE("W44-010 quiet device reuse rejects retained handles invalidated by backend resize")
{
	DeviceSource source;source.device.signal_bits=8;const auto root=DeviceRoot(source);const auto palette=DeviceColours();
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));Frontend::SignalPresenter presenter(backend);REQUIRE(presenter.Update(*root,palette,0));
	REQUIRE(backend.Resize({1024,768,1024,768}));CHECK_FALSE(presenter.Update(*root,palette,0));REQUIRE(backend.Shutdown());
}
TEST_CASE("W42-003 original rail toolbar supplies snapped rail signal and conversion readonly previews", "[.world3d-native]")
{
	InfoFixture fixture;AutoRestoreBackup linked(_settings_client.gui.link_terraform_toolbar,false),control(_ctrl_pressed,false);
	AutoRestoreBackup highlight(_thd);AutoRestoreBackup special(_special_mouse_mode);REQUIRE(Company::GetNumItems());auto *company=*Company::Iterate().begin();
	AutoRestoreBackup local(_local_company,company->index),current(_current_company,company->index);
	UnInitWindowSystem();InitWindowSystem();WindowDesc desc(WindowPosition::Manual,"",0,0,WindowClass::MainToolbar,WindowClass::None,{},{});
	auto *main=new Window(desc);main->window_class=WindowClass::MainToolbar;main->width=800;main->height=24;
	struct Cleanup{~Cleanup(){ResetObjectToPlace();UnInitWindowSystem();}} cleanup;
	CHECK_FALSE(ReadOriginalRailPlacement({160,176}));const auto before=InfoMapBytes();const auto money=company->money;
	auto *toolbar=ShowBuildRailToolbar(RAILTYPE_RAIL);REQUIRE(toolbar);
	for(const auto widget:{WID_RAT_BUILD_NS,WID_RAT_BUILD_X,WID_RAT_BUILD_EW,WID_RAT_BUILD_Y,WID_RAT_AUTORAIL,WID_RAT_CONVERT_RAIL}) {
		ResetObjectToPlace();toolbar->OnClick({},widget,1);_thd.next_drawstyle=HT_RAIL|HT_DIR_X;
		const auto hover=ReadOriginalRailPlacement({168,180});REQUIRE(hover);CHECK(hover->start==Picking::PickTile{10,11});CHECK(hover->end==hover->start);
		CHECK(hover->operation==(widget==WID_RAT_CONVERT_RAIL?Frontend::RailOperation::Convert:Frontend::RailOperation::BuildTile));
		toolbar->OnPlaceObject({168,180},TileXY(10,11));_thd.selend={216,176};
		// The GUI normally commits these displayed-selection bounds before drawstyle.
		_thd.pos={160,176};_thd.size={64,16};_thd.drawstyle=HT_LINE|HT_DIR_X;
		const auto drag=ReadOriginalRailPlacement({216,180});REQUIRE(drag);CHECK(drag->start==Picking::PickTile{10,11});CHECK(drag->end==Picking::PickTile{13,11});CHECK(drag->track==0);
		CHECK(drag->operation==(widget==WID_RAT_CONVERT_RAIL?Frontend::RailOperation::Convert:Frontend::RailOperation::Build));
	}
	ResetObjectToPlace();toolbar->OnClick({},WID_RAT_BUILD_SIGNALS,1);_thd.next_drawstyle=HT_RECT;
	const auto signal=ReadOriginalRailPlacement({168,180});REQUIRE(signal);CHECK(signal->operation==Frontend::RailOperation::Signal);
	CHECK(signal->signal_type==to_underlying(_settings_client.gui.default_signal_type));
	CHECK(FindWindowById(WindowClass::BuildSignal,0));
	CHECK(InfoMapBytes()==before);CHECK(company->money==money);ResetObjectToPlace();CHECK_FALSE(ReadOriginalRailPlacement({168,180}));
}
TEST_CASE("W42-003 source copies native per-track device metadata and reservation without references")
{
	AutoRestoreBackup mode(_game_mode,GameMode::Editor);Snapshot::StopTickSnapshotSource();
	struct Cleanup{~Cleanup(){Snapshot::StopTickSnapshotSource();Invalidate();}} cleanup;
	PoolBase::Clean(PoolType::Normal);
	Map::Allocate(64,64);
	for(auto t:Map::Iterate()){if(IsInnerTile(t))MakeClear(t,ClearGround::Grass,3);else MakeVoid(t);SetTileHeight(t,4);}
	const auto tile=TileXY(8,8);Snapshot::SourceCaptureContext context;context.revision=1;context.generations[{RenderObjectCategory::Tile,tile.base()}]=1;
	for(unsigned track=0;track<6;++track)for(unsigned type=0;type<6;++type)for(unsigned variant=0;variant<2;++variant) {
		const auto tr=static_cast<Track>(track);const uint8_t present=track==3 || track==5?3:12;MakeRailNormal(tile,Owner{2},TrackBits{tr},RAILTYPE_RAIL);SetHasSignals(tile,true);SetPresentSignals(tile,present);SetSignalStates(tile,8);
		SetSignalType(tile,tr,static_cast<SignalType>(type));SetSignalVariant(tile,tr,static_cast<SignalVariant>(variant));SetTrackReservation(tile,TrackBits{tr});
		Snapshot::OpenTTDWorldSource source(context);const auto values=source.ReadChunk({0,0});const auto d=std::ranges::find(values.devices,tile.base(),[](const auto &r){return r.key.authoritative_id;});REQUIRE(d!=values.devices.end());
		CHECK(((d->signal_types>>(3*track))&7)==type);CHECK(((d->signal_variants>>track)&1)==variant);CHECK(d->reservations==(1<<track));CHECK(d->owner==2);CHECK(d->signal_bits==present);CHECK(d->signal_states==8);
	}
}
TEST_CASE("W42-003 signal heads follow native safe track height on slopes and half foundations")
{
	AutoRestoreBackup mode(_game_mode,GameMode::Editor);Snapshot::StopTickSnapshotSource();struct Cleanup{~Cleanup(){Snapshot::StopTickSnapshotSource();Invalidate();}} cleanup;
	PoolBase::Clean(PoolType::Normal);
	Map::Allocate(64,64);ResetRailTypes();for(auto tile:Map::Iterate()){if(IsInnerTile(tile))MakeClear(tile,ClearGround::Grass,3);else MakeVoid(tile);SetTileHeight(tile,8);}
	const auto tile=TileXY(8,8);Snapshot::SourceCaptureContext context;context.revision=1;context.generations[{RenderObjectCategory::Tile,tile.base()}]=1;
	for(uint8_t slope:{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,23,27,29,30}) {
		const std::array corners{TileXY(9,8),TileXY(9,9),TileXY(8,9),tile};for(unsigned c=0;c<4;++c)SetTileHeight(corners[c],8+GetSlopeZInCorner(static_cast<Slope>(slope),static_cast<Corner>(c)));
		for(unsigned track=0;track<6;++track) {
			const auto tr=static_cast<Track>(track);if(GetRailFoundation(static_cast<Slope>(slope),TrackBits{tr})==Foundation::Invalid)continue;
			MakeRailNormal(tile,OWNER_NONE,TrackBits{tr},RAILTYPE_RAIL);SetHasSignals(tile,true);SetPresentSignals(tile,track==3 || track==5?3:12);SetSignalType(tile,tr,SignalType::Block);SetSignalVariant(tile,tr,SignalVariant::Electric);
			for(bool right:{false,true}) {
				Snapshot::OpenTTDWorldSource source(context);Snapshot::SnapshotBuilder builder;Snapshot::PresentationState settings;settings.signals_right=right;
				const auto root=builder.BuildAfterTick(source,{},{},settings,1);REQUIRE(root);const auto parts=Frontend::BuildVoxelDevices(*root,DeviceColours(),0);REQUIRE(parts);
				for(unsigned direction=0;direction<2;++direction) {
					const auto post=std::ranges::find(*parts,uint16_t(track*32+direction*16),&Frontend::SignalPart::slot),head=std::ranges::find(*parts,uint16_t(track*32+direction*16+1),&Frontend::SignalPart::slot);REQUIRE(post!=parts->end());REQUIRE(head!=parts->end());
					unsigned x=unsigned(std::lround(post->instance.transform[3]*16)),y=unsigned(std::lround(post->instance.transform[11]*16));
					if(track==2){x&=~15u;y&=~15u;}if(track==3){x|=15;y|=15;}if(track==4){x|=15;y&=~15u;}if(track==5){x&=~15u;y|=15;}
					CAPTURE(slope,track,right,direction);CHECK(std::abs(head->instance.transform[7]-(GetSlopePixelZ(x,y)/32.f+.46875f))<=1.f/32);
					CHECK(post->instance.transform[5]>0);CHECK(post->instance.transform[7]+post->instance.transform[5]>=head->instance.transform[7]);
				}
			}
		}
	}
}
TEST_CASE("W42-003 native command prepared device fixture has legal landscape components", "[.world3d-native]")
{
	InfoFixture fixture;REQUIRE(Company::GetNumItems());auto *company=*Company::Iterate().begin();AutoRestoreBackup current(_current_company,company->index),local(_local_company,company->index);
	// Normal generation already has towns before any crossing is installed.
	if(!Town::GetNumItems()){auto *town=Town::Create();town->xy=TileXY(20,30);RebuildTownKdtree();}
	{
		AutoRestoreBackup mode(_game_mode,GameMode::Editor);
		AutoRestoreBackup editor_company(_current_company,CompanyID{OWNER_NONE});
		auto clear=ExtractCommandCost(Command<Commands::ClearArea>::Do(DoCommandFlag::Execute,TileXY(40,38),TileXY(23,25),false));
		CAPTURE(clear.GetErrorMessage().base(),clear.GetExtraErrorMessage().base());REQUIRE(clear.Succeeded());
		REQUIRE(ExtractCommandCost(Command<Commands::LevelLand>::Do(DoCommandFlag::Execute,TileXY(40,38),TileXY(23,25),false,LevelMode::Level)).Succeeded());
	}
	for(unsigned variant=0;variant<2;++variant)for(unsigned type=0;type<6;++type) {
		const auto tile=TileXY(25+2*type,28+4*variant);REQUIRE(GetTileSlope(tile)==SLOPE_FLAT);const auto track=static_cast<Track>(type);
		MakeRailNormal(tile,company->index,TrackBits{track},RAILTYPE_RAIL);SetHasSignals(tile,true);SetPresentSignals(tile,type==3 || type==5?3:12);SetSignalStates(tile,0);SetSignalType(tile,track,static_cast<SignalType>(type));SetSignalVariant(tile,track,static_cast<SignalVariant>(variant));MarkTileDirtyByTile(tile);
	}
	for(unsigned i=0;i<2;++i){const auto tile=TileXY(28+5*i,35);REQUIRE(GetTileSlope(tile)==SLOPE_FLAT);const auto *town=CalcClosestTownFromTile(tile);MakeRoadCrossing(tile,company->index,company->index,company->index,static_cast<Axis>(i),RAILTYPE_RAIL,ROADTYPE_ROAD,INVALID_ROADTYPE,town?town->index:TownID::Invalid());SetCrossingBarred(tile,i!=0);MarkTileDirtyByTile(tile);}
	const auto root=Snapshot::PublishAfterGameTick();REQUIRE(root);
	Frontend::RailAppearance rails;for(auto &family:rails.colours)for(auto &c:family)c={100,100,100,255};Frontend::RoadAppearance roads;roads.extended=true;for(auto &c:roads.colours)c={100,100,100,255};
	for(unsigned y=1;y<=2;++y)for(unsigned x=1;x<=2;++x){const auto input=Landscape::AssembleLandscapeChunk(root,{x,y});REQUIRE(input);CHECK(Landscape::BuildTerrain(input->Terrain(),input->Key(),root->width,root->height,input->Foundations()));CHECK(Frontend::BuildVoxelInfrastructure(*input,roads,rails));}
	const auto parts=Frontend::BuildVoxelDevices(*root,DeviceColours(),0);REQUIRE(parts);CHECK(parts->size()>=136);
	// A Normal world has town metadata even on player-owned crossing roads.
	for(unsigned i=0;i<2;++i){const auto tile=TileXY(28+5*i,35);CHECK(GetTownIndex(tile)!=TownID::Invalid());CHECK(ClosestTownFromTile(tile,UINT_MAX)==CalcClosestTownFromTile(tile));}
}
