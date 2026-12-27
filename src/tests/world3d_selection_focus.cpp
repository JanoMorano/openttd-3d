/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/selection_focus.h"
#include "../world3d/picking/terrain_inspection.h"
#include "../world3d/math/camera_navigation.h"
#include "../world3d/world3d.h"
#include "../clear_map.h"
#include "../void_map.h"
#include "../gfx_type.h"
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Picking;
static void CheckFocusFit(const CameraState &camera,const CameraDomain &domain,Bounds3 bounds) {
	const auto matrices=BuildCameraMatrices(camera,domain);REQUIRE(matrices);
	for(float x:{bounds.min.x,bounds.max.x})for(float y:{bounds.min.y,bounds.max.y})for(float z:{bounds.min.z,bounds.max.z}) {
		const std::array<float,4> point{x,y,z,1};std::array<double,4> clip{};
		for(int row=0;row<4;++row)for(int col=0;col<4;++col)clip[row]+=matrices->view_projection.values[col*4+row]*point[col];
		REQUIRE(clip[3]>0);CHECK(std::abs(clip[0]/clip[3])<=1/1.1+1e-5);CHECK(std::abs(clip[1]/clip[3])<=1/1.1+1e-5);CHECK(clip[2]/clip[3]>=0);CHECK(clip[2]/clip[3]<=1);
	}
}
TEST_CASE("W10-012 selected tile industry and complete consist fit all corners with ten percent margin") {
	const RenderObjectKey front{RenderObjectCategory::Vehicle,10,101},tail{RenderObjectCategory::Vehicle,11,102};
	const auto canonical=[&](RenderObjectKey key)->std::optional<RenderObjectKey>{return key==tail?front:key;};
	const std::array actors{PickBound{front,PickLayer::Vehicle,{{20,1,10},{21,2,11}},{20,10}},PickBound{tail,PickLayer::Vehicle,{{25,2,15},{26,3,16}},{25,15}},PickBound{{RenderObjectCategory::Vehicle,99,102},PickLayer::Vehicle,{{50,1,50},{51,2,51}},{50,50}}};
	const std::array selected{PickBound{{RenderObjectCategory::Tile,65,77},PickLayer::Terrain,{{1,0,1},{2,.5f,2}},{1,1}},
		PickBound{{RenderObjectCategory::Industry,5,103},PickLayer::Structure,{{5,1,8},{12,4,18}},{5,8}},actors[1]};
	for(size_t item=0;item<selected.size();++item) {
		const auto bounds=SelectionFocusBounds(selected[item],actors,canonical);REQUIRE(bounds);
		if(item==2) {CHECK(bounds->min.x==20);CHECK(bounds->max.x==26);CHECK(bounds->min.z==10);CHECK(bounds->max.z==16);}
		else {CHECK(bounds->min.x==selected[item].bounds.min.x);CHECK(bounds->max.z==selected[item].bounds.max.z);}
		for(float aspect:{.25f,1.0f,4.0f})for(float pitch:{20.0f,55.0f,85.0f}) {
			CameraDomain domain{{{0,0,0},{64,64,64}},aspect};CameraState camera;camera.yaw=137;camera.pitch=pitch;
			REQUIRE(CenterCameraOnBounds(camera,domain,bounds));CHECK(camera.yaw==137);CHECK(camera.pitch==pitch);CheckFocusFit(camera,domain,*bounds);
		}
	}
}
TEST_CASE("W10-012 missing deleted reused or malformed selection cannot mutate camera") {
	const PickBound selected{{RenderObjectCategory::Vehicle,3,104},PickLayer::Vehicle,{{1,1,1},{2,2,2}},{1,1}};
	const auto same=[](RenderObjectKey key)->std::optional<RenderObjectKey>{return key;};
	CHECK_FALSE(SelectionFocusBounds({},std::span<const PickBound>{},same));
	const auto deleted=SelectionFocusBounds(selected,{},[](RenderObjectKey)->std::optional<RenderObjectKey>{return {};});CHECK_FALSE(deleted);
	auto reused=selected;++reused.key.generation;const auto bounds=SelectionFocusBounds(selected,std::span{&reused,1},[&](RenderObjectKey key)->std::optional<RenderObjectKey>{return key==reused.key?std::optional(key):std::nullopt;});CHECK_FALSE(bounds);
	auto malformed=selected;malformed.bounds.min.x=NAN;CHECK_FALSE(SelectionFocusBounds(malformed,{},same));
	CameraState camera;const CameraDomain domain{{{0,0,0},{64,64,64}},1};REQUIRE(ValidateCameraState(camera,domain));const auto before=BuildCameraMatrices(camera,domain)->view_projection.values;
	CHECK_FALSE(CenterCameraOnBounds(camera,domain,deleted));CHECK(BuildCameraMatrices(camera,domain)->view_projection.values==before);
}
TEST_CASE("W10-012 native camera focus preserves the owned primary selection") {
	struct Cleanup {~Cleanup(){SetRendererAvailable(false);World3D::Invalidate();}} cleanup;
	Map::Allocate(64,64);for(auto tile:Map::Iterate()) {if(IsInnerTile(tile))MakeClear(tile,ClearGround::Grass,3);else MakeVoid(tile);SetTileHeight(tile,0);}
	World3D::Invalidate();SetRendererAvailable(true);REQUIRE(HandleKeypress(WKC_CTRL|WKC_F3));
	TerrainInspection selection;auto root=std::make_shared<Snapshot::WorldSnapshot>();root->world_epoch=77;TerrainInspectionFrame frame;frame.source=root;selection.Present(frame);
	const PickBound object{{RenderObjectCategory::Industry,5,103},PickLayer::Structure,{{5,1,8},{12,4,18}},{5,8}};const PickResult hit{object.key,object.layer,1,{5,4,8},{0,1,0},object.tile};REQUIRE(selection.SelectPresentedBound(77,hit,object));
	const auto before=GetStrategyCameraState(1);REQUIRE(before);REQUIRE(CenterOnSelectionBounds(object.bounds,1));const auto after=GetStrategyCameraState(1);REQUIRE(after);
	CHECK(after->yaw==before->yaw);CHECK(after->pitch==before->pitch);REQUIRE(selection.Selected());CHECK(selection.Selected()->key==object.key);CheckFocusFit(*after,{{{0,0,0},{64,63.75f,64}},1},object.bounds);
}
