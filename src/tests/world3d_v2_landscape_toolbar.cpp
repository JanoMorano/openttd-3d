/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/ui/landscape_toolbar.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/ui/construction_presenter.h"
#include <fstream>
using namespace World3D;
using namespace World3D::UI;
using namespace World3D::Frontend;
TEST_CASE("W40-006 toolbar selects each tool once and rejects disabled UI modifiers and repeat")
{
	LandscapeToolbar toolbar;
	for (unsigned i=1; i<=8; ++i) {
		UiInputResult click; click.action=UiAction{UiActionKind::Activate,LandscapeToolControl+i};
		CHECK(toolbar.Route(click,true)); CHECK(toolbar.Current().kind==LandscapeTool(i));
		CHECK(toolbar.Route(click,true)); CHECK(toolbar.Current().kind==LandscapeTool::None);
		UiInputEvent key{UiEventKind::KeyDown}; key.text=std::to_string(i);
		UiInputResult routed{false,false,{},key}; CHECK(toolbar.Route(routed,true)); CHECK(toolbar.Current().kind==LandscapeTool(i));
		for (unsigned modifier=0; modifier<5; ++modifier) {
			auto blocked=routed; auto &e=*blocked.world;
			if (modifier==0) e.shift=true; if(modifier==1) e.control=true; if(modifier==2) e.alt=true;
			if(modifier==3) e.command=true; if(modifier==4) e.repeat=true;
			CHECK_FALSE(toolbar.Route(blocked,true)); CHECK(toolbar.Current().kind==LandscapeTool(i));
		}
		CHECK_FALSE(toolbar.Route({},true)); CHECK(toolbar.Current().kind==LandscapeTool(i));
		toolbar.Reset();
	}
	for (auto tool:{LandscapeTool::River,LandscapeTool::Sea}) {
		UiInputResult click; click.action=UiAction{UiActionKind::Activate,LandscapeToolControl+unsigned(tool)};
		CHECK_FALSE(toolbar.Route(click,false)); CHECK(toolbar.Current().kind==LandscapeTool::None);
	}
}
TEST_CASE("W40-006 active and unavailable tools have distinct visible voxel colours")
{
	const auto root=std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
	std::ifstream file(root/"build/v2/W36-004/menu.pack.json"); const std::string bytes{std::istreambuf_iterator<char>(file),{}};
	const auto pack=ReadUiVoxelPack(bytes); REQUIRE(pack);
	LandscapeToolbar toolbar; std::array<TextRun,8> labels{};
	auto idle=BuildWorldHud(pack.Value(),{800,600,800,600},{7,11,9},TextRun{}); REQUIRE(idle);
	REQUIRE(AppendLandscapeToolbar(idle.Value(),pack.Value(),toolbar,labels,true));
	UiInputResult click; click.action=UiAction{UiActionKind::Activate,LandscapeToolControl+1}; REQUIRE(toolbar.Route(click,true));
	auto active=BuildWorldHud(pack.Value(),{800,600,800,600},{7,12,9},TextRun{}); REQUIRE(active);
	REQUIRE(AppendLandscapeToolbar(active.Value(),pack.Value(),toolbar,labels,false));
	const auto colours=[](const UiScene &s,uint32_t id)->const auto & { const auto e=std::find_if(s.elements.begin(),s.elements.end(),[=](const auto &e){return e.id==id;}); REQUIRE(e!=s.elements.end()); return s.meshes[e->mesh_index].descriptor.colours; };
	CHECK(colours(idle.Value(),8301)!=colours(active.Value(),8301));
	CHECK(colours(idle.Value(),8307)!=colours(active.Value(),8307));
	CHECK(colours(idle.Value(),8302)==colours(active.Value(),8302));
}
TEST_CASE("W40-006 world construction overlay retires mesh material and object and rejects stale epoch")
{
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({640,400,640,400}));
	ConstructionOverlay overlay(backend); ConstructionPreview preview{}; preview.intent.epoch=9; preview.stamp={7,11,9};
	Scene::MeshDescriptor mesh; mesh.positions={{0,0,0},{0,0,1},{1,0,0}}; mesh.normals=std::vector<Vec3>(3,{0,1,0});
	mesh.uv0={{0,0},{0,0},{0,0}}; mesh.colours=std::vector<std::array<float,4>>(3,{0,1,0,1}); mesh.company_mask={0,0,0}; mesh.indices={0,1,2}; mesh.bounds={{0,0,0},{1,0,1}};
	preview.geometry=mesh; REQUIRE(overlay.Replace(preview)); CHECK(backend.Objects()->LiveCount()==1);
	CHECK(backend.Meshes()->LiveCount()==1); CHECK(backend.Materials()->LiveCount()==1);
	auto bad=preview; bad.stamp.world_epoch=10; CHECK_FALSE(overlay.Replace(bad)); CHECK(backend.Objects()->LiveCount()==1);
	REQUIRE(overlay.Replace(preview)); CHECK(backend.Objects()->LiveCount()==1);
	REQUIRE(overlay.Clear()); REQUIRE(overlay.Clear()); CHECK(backend.Objects()->LiveCount()==0); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0);
}
TEST_CASE("W40-006 active selection survives camera pan but cancels on focus Escape and menu reset")
{
	LandscapeToolbar toolbar; UiInputResult select; select.action=UiAction{UiActionKind::Activate,LandscapeToolControl+1};
	for (unsigned cancellation=0; cancellation<3; ++cancellation) {
		REQUIRE(toolbar.Route(select,true));
		UiInputResult pan{false,false,{},UiInputEvent{UiEventKind::Down,{300,300},UiButton::Middle}};
		CHECK_FALSE(toolbar.Route(pan,true)); CHECK(toolbar.Current().kind==LandscapeTool::Raise);
		if(cancellation==0) { UiInputResult lost; lost.cancel_world=true; CHECK(toolbar.Route(lost,true)); }
		if(cancellation==1) { UiInputResult escape; escape.action=UiAction{UiActionKind::Cancel,0}; CHECK(toolbar.Route(escape,true)); }
		if(cancellation==2) toolbar.Reset();
		CHECK(toolbar.Current().kind==LandscapeTool::None);
	}
}
TEST_CASE("W40-006 genuine volume buttons and glyphs hit route at both scales and backing sizes")
{
	const auto root=std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
	std::ifstream file(root/"build/v2/W36-004/menu.pack.json"); REQUIRE(file.good());
	const std::string bytes{std::istreambuf_iterator<char>(file),{}}; const auto pack=ReadUiVoxelPack(bytes); REQUIRE(pack);
	for(unsigned scale:{1,2}) for(unsigned backing:{1,2}) {
		const Backend::SurfaceExtent extent{640,400,640*backing,400*backing}; const SceneStamp stamp{7,11,9};
		auto scene=BuildWorldHud(pack.Value(),extent,stamp,TextRun{}, {},scale); REQUIRE(scene);
		LandscapeToolbar toolbar; std::array<TextRun,8> text{};
		for (auto &run : text) { run={"L",5,6,{}}; GlyphCoverage glyph; glyph.glyph_id=77; glyph.advance=5; glyph.width=3; glyph.height=2; glyph.alpha={255,255,0,0,255,0}; run.glyphs.push_back(glyph); }
		REQUIRE(AppendLandscapeToolbar(scene.Value(),pack.Value(),toolbar,text,true,scale));
		CHECK_FALSE(AppendLandscapeToolbar(scene.Value(),pack.Value(),toolbar,text,true,scale));
		UiInputRouter router; router.Present(std::make_shared<const UiScene>(scene.Value()));
		for(const auto &e:scene.Value().elements) if(e.id>LandscapeToolControl && e.id<=LandscapeToolControl+8) {
			CHECK(e.logical_bounds.x>=0); CHECK(e.logical_bounds.y>=0);
			CHECK(e.logical_bounds.x+e.logical_bounds.width<=640); CHECK(e.logical_bounds.y+e.logical_bounds.height<=400);
			const auto &mesh=scene.Value().meshes[e.mesh_index].descriptor;
			CHECK(Scene::ValidateMeshDescriptor(mesh)); CHECK(mesh.bounds.max.z>mesh.bounds.min.z);
			const auto &r=e.logical_bounds; const Backend::LogicalPoint p{r.x+r.width/2,r.y+r.height/2};
			CHECK(router.Route({UiEventKind::Down,p,UiButton::Left},stamp).consumed);
			const auto up=router.Route({UiEventKind::Up,p,UiButton::Left},stamp); REQUIRE(up.action); CHECK(up.action->target==e.id); CHECK_FALSE(up.world);
		}
		CHECK(std::count_if(scene.Value().elements.begin(),scene.Value().elements.end(),[](const auto &e){return e.id>=8401 && e.id<=8408 && e.kind==UiControlKind::Decoration;})==8);
		ConstructionPreview preview; preview.stamp=stamp; preview.lines={"L","L","L"}; const std::array<TextRun,3> lines{text[0],text[0],text[0]};
		REQUIRE(AppendConstructionPanel(scene.Value(),pack.Value(),preview,lines,scale,136));
		const auto panel=std::find_if(scene.Value().elements.begin(),scene.Value().elements.end(),[](const auto &e){return e.id==8200;}); REQUIRE(panel!=scene.Value().elements.end());
		CHECK(panel->logical_bounds.y>=136*scale);
		for (const auto &label : scene.Value().elements) if (label.id>=8201 && label.id<=8203) {
			CHECK(label.logical_bounds.y>=panel->logical_bounds.y); CHECK(label.logical_bounds.y+label.logical_bounds.height<=panel->logical_bounds.y+panel->logical_bounds.height);
		}
	}
}
