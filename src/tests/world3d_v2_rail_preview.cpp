/* OpenTTD-3D, GNU GPL version 2. */
#include "../stdafx.h"
#include "../world3d/coordinate.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/ui/construction_presenter.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../rail_gui.h"
#include "../rail_cmd.h"
#include "../clear_map.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../command_func.h"
#include "../core/pool_type.hpp"
#include "../core/random_func.hpp"
#include "../tilehighlight_func.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../widgets/rail_widget.h"
#include "../table/strings.h"
#include "world3d_v2_info_fixture.h"
using namespace World3D;
using namespace World3D::Frontend;
TEST_CASE("W42-008 only original single-signal no-track sentinel is admitted")
{
	for(unsigned op=0;op<=uint8_t(RailOperation::RemoveSignalDrag);++op) {
		RailIntent a;a.operation=static_cast<RailOperation>(op);a.track=255;
		CHECK(ValidRailIntent(a)==(a.operation==RailOperation::Signal || a.operation==RailOperation::RemoveSignal));
		for(unsigned track:{6u,7u,254u}){a.track=track;CHECK_FALSE(ValidRailIntent(a));}
	}
}
TEST_CASE("W42-008 real signal toolbar empty-ground preview returns native error without backend failure", "[.world3d-ni]")
{
	AutoRestoreBackup settings(_settings_game);InfoFixture fixture;struct Cleanup{~Cleanup(){Snapshot::StopTickSnapshotSource();PoolBase::Clean(PoolType::Normal);}}cleanup;
	auto *company=*Company::Iterate().begin();AutoRestoreBackup actor(_current_company,company->index),local(_local_company,company->index);AutoRestoreBackup pause(_pause_mode,PauseModes{});AutoRestoreBackup highlight(_thd);AutoRestoreBackup special(_special_mouse_mode);AutoRestoreBackup control(_ctrl_pressed,false);AutoRestoreBackup linked(_settings_client.gui.link_terraform_toolbar,false);
	UnInitWindowSystem();InitWindowSystem();WindowDesc desc(WindowPosition::Manual,"",0,0,WindowClass::MainToolbar,WindowClass::None,{},{});auto *main=new Window(desc);main->window_class=WindowClass::MainToolbar;main->width=800;main->height=24;struct Windows{~Windows(){ResetObjectToPlace();UnInitWindowSystem();}}windows;
	TileIndex tile=INVALID_TILE;for(auto candidate:Map::Iterate())if(TileX(candidate)>3 && TileY(candidate)>3 && IsTileType(candidate,TileType::Clear) && GetTileSlope(candidate)==SLOPE_FLAT){tile=candidate;break;}REQUIRE(tile!=INVALID_TILE);
	_thd.pos=_thd.new_pos={int(TileX(tile)*TILE_SIZE),int(TileY(tile)*TILE_SIZE)};_thd.size=_thd.new_size={TILE_SIZE,TILE_SIZE};_thd.outersize={};_thd.offs={};_thd.diagonal=false;
	auto *toolbar=ShowBuildRailToolbar(RAILTYPE_RAIL);REQUIRE(toolbar);toolbar->OnClick({},WID_RAT_BUILD_SIGNALS,1);
	const auto root=Snapshot::LatestTickSnapshot();REQUIRE(root);const auto epoch=root->world_epoch;const auto before=InfoMapBytes();const auto money=company->money;const auto random=_random;
	ConstructionCommands commands;UI::NativeConstructionPresenter presenter;
	for(bool remove:{false,true}) {
		if(remove)toolbar->OnClick({},WID_RAT_REMOVE,1);
		const auto a=ReadOriginalRailPlacement({int(TileX(tile)*TILE_SIZE+8),int(TileY(tile)*TILE_SIZE+8)});REQUIRE(a);CHECK(a->track==255);CHECK(a->operation==(remove?RailOperation::RemoveSignal:RailOperation::Signal));
		const auto expected=remove?Command<Commands::RemoveSignal>::Unsafe<CommandCallback>(StringID{0},nullptr,true,true,tile,{tile,Track::Invalid}):Command<Commands::BuildSignal>::Unsafe<CommandCallback>(StringID{0},nullptr,true,true,tile,{tile,Track::Invalid,static_cast<SignalType>(a->signal_type),static_cast<SignalVariant>(a->signal_variant),a->convert_signal,a->skip_existing,a->control,static_cast<SignalType>(a->cycle_start),static_cast<SignalType>(a->cycle_stop),a->direction_cycles,a->signals_copy});
		REQUIRE(expected.Failed());REQUIRE(expected.GetErrorMessage()==STR_ERROR_THERE_IS_NO_RAILROAD_TRACK);
		const ConstructionIntent intent{epoch,company->index.base(),*a};const auto query=commands.QueryConstruction(intent);CHECK(query.disposition==ConstructionDisposition::Failed);CHECK(query.cost.GetErrorMessage()==expected.GetErrorMessage());CHECK(query.cost.GetCost()==expected.GetCost());
		const float x=TileX(tile),z=TileY(tile),h=TileHeight(tile)*World3D::Coordinate::HEIGHT_SCALE;const PresentedPickTriangle facet{{Vec3{x,h,z},Vec3{x,h,z+1},Vec3{x+1,h,z+1}},Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,tile.base()),Picking::PickLayer::Terrain,{TileX(tile),TileY(tile)}};
		const auto preview=presenter.Query(intent,{1,root->revision,epoch},{&facet,1});REQUIRE(preview);CHECK(preview.Value().query.cost.GetErrorMessage()==expected.GetErrorMessage());REQUIRE(preview.Value().geometry);for(const auto &colour:preview.Value().geometry->colours)CHECK(colour==std::array<float,4>{1,.1f,.1f,1});
		CHECK(InfoMapBytes()==before);CHECK(company->money==money);CHECK(_random.state[0]==random.state[0]);CHECK(_random.state[1]==random.state[1]);
	}
}
