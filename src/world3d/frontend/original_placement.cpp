/* OpenTTD-3D, GNU GPL version 2. */
#include "../../stdafx.h"
#include "original_placement.h"
#include "original_facility_placement.h"
#include "render_guard.h"
#include "../../window_gui.h"
#include "../../viewport_func.h"
#include "../../tilehighlight_func.h"
#include "../../tilehighlight_type.h"
#include "../../openttd.h"
#include "../../company_func.h"
#include "../../terraform_gui.h"
#include "../../tree_gui.h"
#include "../../road_gui.h"
#include "../../rail_gui.h"
#include "../../widgets/terraform_widget.h"
#include "../../widgets/dock_widget.h"
namespace World3D::Frontend {
void CopyOriginalFacilityCoverage(FacilityIntent &out)
{
	out.coverage.reset();
	const bool station=out.operation==FacilityOperation::RailStation || out.operation==FacilityOperation::RemoveRailStation || out.operation==FacilityOperation::RoadStop || out.operation==FacilityOperation::RemoveRoadStop || out.operation==FacilityOperation::Dock || out.operation==FacilityOperation::Airport;
	const int units=int(TILE_SIZE);
	if(station && _settings_client.gui.station_show_coverage && _thd.new_outersize.x!=0)out.coverage=FacilityCoverage{_thd.offs.x/units,_thd.offs.y/units,_thd.new_outersize.x/units,_thd.new_outersize.y/units};
}
Vec3 OriginalPlacementPosition(const Picking::PickResult &hit,uint32_t width)
{
	if(!hit.route_surface)return hit.point;
	return {hit.key.authoritative_id%width+(hit.point.x-std::floor(hit.point.x)),hit.point.y,hit.key.authoritative_id/width+(hit.point.z-std::floor(hit.point.z))};
}
std::optional<ConstructionIntent> ReadOriginalPlacementIntent(uint64_t epoch)
{
	if(!ProcessRenderGuard().OriginalGuiEnabled() || !epoch || (_game_mode!=GameMode::Normal && _game_mode!=GameMode::Editor))return {};
	if(const auto bridge=ReadOriginalBridgeSelection())return ConstructionIntent{epoch,_local_company.base(),*bridge};
	if((_thd.place_mode&HT_DRAG_MASK)==HT_NONE)return {};
	const auto *window=_thd.GetCallbackWnd();if(!window)return {};
	const auto point=GetTileBelowCursor();if(point.x<0 || point.y<0)return {};
	for(const auto read:{ReadOriginalRailFacilityPlacement,ReadOriginalRoadFacilityPlacement,ReadOriginalAirFacilityPlacement,ReadOriginalWaterFacilityPlacement})if(const auto facility=read(point))return ConstructionIntent{epoch,_local_company.base(),*facility};
	if(const auto road=ReadOriginalRoadPlacement(point))return ConstructionIntent{epoch,_local_company.base(),*road};
	if(const auto rail=ReadOriginalRailPlacement(point))return ConstructionIntent{epoch,_local_company.base(),*rail};
	if(const auto bridge=ReadOriginalRoadStructurePlacement(point))return ConstructionIntent{epoch,_local_company.base(),*bridge};
	if(const auto bridge=ReadOriginalRailStructurePlacement(point))return ConstructionIntent{epoch,_local_company.base(),*bridge};
	const bool editor=_game_mode==GameMode::Editor;
	const bool terraform=window->window_class==WindowClass::ScenarioGenerateLandscape;
	const auto lowered=[&](WidgetID widget){return window->IsWidgetLowered(widget);};
	std::optional<LevelAction> level;
	bool clear=false;std::optional<uint8_t> tree;std::optional<WaterKind> water;
	if(terraform) {
		const auto widgets=editor?std::array<WidgetID,4>{WID_ETT_RAISE_LAND,WID_ETT_LOWER_LAND,WID_ETT_LEVEL_LAND,WID_ETT_DEMOLISH}:std::array<WidgetID,4>{WID_TT_RAISE_LAND,WID_TT_LOWER_LAND,WID_TT_LEVEL_LAND,WID_TT_DEMOLISH};
		if(lowered(widgets[0]))level=LevelAction::Raise;
		else if(lowered(widgets[1]))level=LevelAction::Lower;
		else if(lowered(widgets[2]))level=LevelAction::Level;
		else clear=lowered(widgets[3]);
		if(editor && level && *level!=LevelAction::Level && GetEditorTerraformSize()!=1)return {};
	} else if(window->window_class==WindowClass::BuildTrees)tree=GetTreePlacementPreviewType();
	else if(window->window_class==(editor?WindowClass::ScenarioBuildToolbar:WindowClass::BuildToolbar) && window->window_number==to_underlying(TransportType::Water)) {
		/* Other construction toolbars have different widget inventories. */
		if(lowered(WID_DT_CANAL))water=editor && _ctrl_pressed?WaterKind::Sea:WaterKind::Canal;
		else if(editor && lowered(WID_DT_RIVER))water=WaterKind::River;
	}
	if(!level && !clear && !tree && !water)return {};
	const auto tile=[](Point p){return Picking::PickTile{uint32_t(p.x/TILE_SIZE),uint32_t(p.y/TILE_SIZE)};};
	Point snapped=point;if(level) {snapped.x+=TILE_SIZE/2;snapped.y+=TILE_SIZE/2;}
	auto start=tile(snapped),end=start;
	if(_special_mouse_mode==SpecialMouseMode::Sizing) {
		if(_thd.selend.x<0 || _thd.selend.y<0)return {};
		start=tile(_thd.selstart);end=tile(_thd.selend);
	}
	if(start.x>=Map::SizeX() || start.y>=Map::SizeY() || end.x>=Map::SizeX() || end.y>=Map::SizeY())return {};
	ConstructionIntent out{epoch,_local_company.base(),TerraformIntent{}};
	if(level)out.action=LevelIntent{start,end,_ctrl_pressed,*level};
	else if(clear)out.action=ClearIntent{start,end,_ctrl_pressed};
	else if(tree)out.action=TreeIntent{start,end,*tree,_ctrl_pressed};
	else out.action=WaterIntent{start,end,*water,editor && *water!=WaterKind::River?false:_ctrl_pressed};
	return out;
}
}
