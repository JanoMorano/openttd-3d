/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/ui/menu_presenter.h"
#include <fstream>
using namespace World3D;
using namespace World3D::UI;
namespace {
constexpr Frontend::SceneStamp STAMP{7, 19, 0};
Content::VoxelPack Pack()
{
	const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
	std::ifstream file(root / "build/v2/W36-005/menu.pack.json"); REQUIRE(file.good());
	const std::string bytes{std::istreambuf_iterator<char>(file), {}}; const auto pack = ReadUiVoxelPack(bytes); REQUIRE(pack); return pack.Value();
}
// Pure layout needs occupied copied values, not a pretend native font/cache.
std::map<StringID, TextRun> LiteralText()
{
	std::map<StringID, TextRun> values;
	for (auto id : MenuPresenter::RequiredTextIds()) {
		TextRun text{"L", 8, 8, {}}; GlyphCoverage glyph;
		glyph.width = 2; glyph.height = 2; glyph.advance = 8; glyph.alpha = {255, 0, 255, 255};
		text.glyphs.push_back(glyph); values.emplace(id, std::move(text));
	}
	return values;
}
const UiElement &Find(const UiScene &scene, uint32_t id)
{
	const auto found = std::find_if(scene.elements.begin(), scene.elements.end(), [=](const auto &element) { return element.id == id; });
	REQUIRE(found != scene.elements.end()); return *found;
}
Backend::LogicalPoint Centre(const UiScene &scene, const UiElement &element)
{
	const auto p = element.anchors.at("label"); const auto &m = scene.camera.matrices.view_projection.values;
	const double x = m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12];
	const double y = m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13];
	const double w = m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15];
	return {(x / w + 1) * scene.camera.extent.logical_width / 2, (1 - y / w) * scene.camera.extent.logical_height / 2};
}
}
TEST_CASE("W36-005 M1 allowlist and phase cannot expose unfinished game actions")
{
	MenuState state; auto items = MenuPresenter::Items(Frontend::Phase::Menu, state);
	const std::array<bool, 6> expected{true, false, false, false, true, true};
	for (size_t i = 0; i < items.size(); ++i) {
		CHECK(items[i].id == 200 + i); CHECK(items[i].enabled == expected[i]);
		if (!expected[i]) CHECK(items[i].reason != INVALID_STRING_ID);
		state.entries[i].enabled = true;
	}
	items = MenuPresenter::Items(Frontend::Phase::Menu, state);
	for (size_t i = 0; i < items.size(); ++i) CHECK(items[i].enabled == expected[i]);
	for (auto phase : {Frontend::Phase::Boot, Frontend::Phase::Generating, Frontend::Phase::World, Frontend::Phase::Error, Frontend::Phase::Stopping})
		for (const auto &item : MenuPresenter::Items(phase, state)) {
			CHECK_FALSE(item.enabled); CHECK_FALSE(MenuPresenter::Resolve(phase, state, {UiActionKind::Activate, item.id}));
		}
	CHECK_FALSE(MenuPresenter::Resolve(Frontend::Phase::Menu, state, {UiActionKind::Activate, 999}));
	CHECK_FALSE(MenuPresenter::Resolve(Frontend::Phase::Menu, state, {UiActionKind::Cancel, 200}));
	state.entries[0].enabled = false;
	CHECK_FALSE(MenuPresenter::Resolve(Frontend::Phase::Menu, state, {UiActionKind::Activate, 200}));
}
TEST_CASE("W36-005 menu is owned solid geometry with non-intercepting labels at both scales")
{
	const auto pack = Pack(); const auto text = LiteralText(); REQUIRE(MenuPresenter::RequiredTextIds().size() >= 10);
	for (const Backend::SurfaceExtent extent : {Backend::SurfaceExtent{640, 400, 640, 400}, {1280, 800, 2560, 1600}, {1920, 1080, 1920, 1080}}) {
		const MenuPresenter presenter(pack, text, extent, STAMP); const auto result = presenter.Present(Frontend::Phase::Menu, MenuState{}); REQUIRE(result);
		const auto &scene = result.Value(); CHECK(scene.stamp.scene_revision == 19); CHECK(scene.elements.size() >= 16);
		for (const auto &element : scene.elements) {
			CHECK(element.world_bounds.max.z > element.world_bounds.min.z);
			CHECK(Scene::ValidateMeshDescriptor(scene.meshes.at(element.mesh_index).descriptor));
		}
		const auto &preview = Find(scene, MenuControlId(MenuChoice::Preview)); CHECK(preview.enabled); CHECK(preview.focused);
		CHECK_FALSE(Find(scene, MenuControlId(MenuChoice::NewGame)).enabled);
		const auto &island = Find(scene, 10), &tree = Find(scene, 11);
		CHECK(island.kind == UiControlKind::Decoration); CHECK(tree.kind == UiControlKind::Decoration);
		CHECK(island.transform.scale.x == Approx(island.transform.scale.y)); CHECK(island.transform.scale.x == Approx(island.transform.scale.z));
		CHECK(std::abs(island.transform.rotation.x) > 0.1f); CHECK(std::abs(island.transform.rotation.y) > 0.1f);
		CHECK(island.anchors.at("tree").x == Approx(tree.anchors.at("root").x));
		CHECK(island.anchors.at("tree").y == Approx(tree.anchors.at("root").y));
		CHECK(island.anchors.at("tree").z == Approx(tree.anchors.at("root").z));
		UiInputRouter router; router.Present(std::make_shared<UiScene>(scene)); const auto point = Centre(scene, preview);
		router.Route({UiEventKind::Down, point, UiButton::Left}, STAMP);
		const auto click = router.Route({UiEventKind::Up, point, UiButton::Left}, STAMP); REQUIRE(click.action); CHECK_FALSE(click.world);
		CHECK(MenuPresenter::Resolve(Frontend::Phase::Menu, MenuState{}, *click.action) == MenuIntent::OpenPreview);
	}
}
TEST_CASE("W36-005 keyboard and pointer yield one intent while unavailable controls yield none")
{
	const auto pack = Pack(); const auto text = LiteralText(); const MenuPresenter presenter(pack, text, {1280, 800, 1280, 800}, STAMP);
	MenuState state; const auto built = presenter.Present(Frontend::Phase::Menu, state); REQUIRE(built);
	auto scene = std::make_shared<UiScene>(built.Value()); UiInputRouter router; router.Present(scene);
	std::vector<MenuIntent> intents;
	const auto dispatch = [&](const UiInputEvent &event) {
		const auto result = router.Route(event, STAMP); CHECK_FALSE(result.world);
		if (result.action) if (const auto intent = MenuPresenter::Resolve(Frontend::Phase::Menu, state, *result.action)) intents.push_back(*intent);
	};
	for (auto choice : {MenuChoice::Preview, MenuChoice::Settings, MenuChoice::Quit}) {
		const auto point = Centre(*scene, Find(*scene, MenuControlId(choice)));
		dispatch({UiEventKind::Down, point, UiButton::Left}); dispatch({UiEventKind::Up, point, UiButton::Left}); dispatch({UiEventKind::Up, point, UiButton::Left});
	}
	CHECK(intents == std::vector<MenuIntent>{MenuIntent::OpenPreview, MenuIntent::OpenSettings, MenuIntent::Quit});
	for (auto choice : {MenuChoice::NewGame, MenuChoice::Load, MenuChoice::Multiplayer}) {
		const auto point = Centre(*scene, Find(*scene, MenuControlId(choice)));
		dispatch({UiEventKind::Down, point, UiButton::Left}); dispatch({UiEventKind::Up, point, UiButton::Left});
	}
	CHECK(intents.size() == 3); intents.clear(); router.Reset(); router.Present(scene);
	UiInputEvent enter{UiEventKind::KeyDown}; enter.key = UiKey::Enter; enter.native_key = 36;
	UiInputEvent tab{UiEventKind::KeyDown}; tab.key = UiKey::Tab; tab.native_key = 48;
	for (int i = 0; i < 3; ++i) {
		dispatch(enter); enter.repeat = true; dispatch(enter); enter.repeat = false; enter.kind = UiEventKind::KeyUp; dispatch(enter); enter.kind = UiEventKind::KeyDown;
		dispatch(tab);
	}
	CHECK(intents == std::vector<MenuIntent>{MenuIntent::OpenPreview, MenuIntent::OpenSettings, MenuIntent::Quit});
	state.focused = MenuControlId(MenuChoice::Settings); state.hovered = MenuControlId(MenuChoice::Load);
	const auto returned = presenter.Present(Frontend::Phase::Menu, state); REQUIRE(returned);
	router.Reset(); router.Present(std::make_shared<UiScene>(returned.Value())); CHECK(router.Focused() == state.focused);
	CHECK(Find(returned.Value(), state.focused).focused);
}
TEST_CASE("W36-005 missing text or unusable surface cannot silently become a placeholder menu")
{
	const auto pack = Pack(); auto text = LiteralText(); text.clear();
	CHECK_FALSE(MenuPresenter(pack, text, {1280, 800, 1280, 800}, STAMP).Present(Frontend::Phase::Menu, MenuState{}));
	text = LiteralText(); CHECK_FALSE(MenuPresenter(pack, text, {}, STAMP).Present(Frontend::Phase::Menu, MenuState{}));
	CHECK_FALSE(MenuPresenter(pack, text, {320, 240, 320, 240}, STAMP).Present(Frontend::Phase::Menu, MenuState{}));
	auto bad = pack; for (auto &model : bad.models) if (model.id == "menu_island") model.anchors.erase("tree");
	CHECK_FALSE(MenuPresenter(bad, text, {1280, 800, 1280, 800}, STAMP).Present(Frontend::Phase::Menu, MenuState{}));
	auto world_stamp = STAMP; world_stamp.world_epoch = 1;
	CHECK_FALSE(MenuPresenter(pack, text, {1280, 800, 1280, 800}, world_stamp).Present(Frontend::Phase::Menu, MenuState{}));
}
TEST_CASE("W36-005 disabled feedback and retained focus change actual geometry")
{
	const auto pack = Pack(); auto text = LiteralText(); MenuState state;
	const auto base = MenuPresenter(pack, text, {1280, 800, 1280, 800}, STAMP).Present(Frontend::Phase::Menu, state); REQUIRE(base);
	state.focused = MenuControlId(MenuChoice::Settings); state.hovered = MenuControlId(MenuChoice::Load);
	const auto items = MenuPresenter::Items(Frontend::Phase::Menu, state); const auto reason = items[2].reason; REQUIRE(text.contains(reason));
	text[reason].glyphs[0].alpha = {255, 0, 0, 0}; // Exactly one occupied reason glyph cell.
	const auto changed = MenuPresenter(pack, text, {1280, 800, 1280, 800}, STAMP).Present(Frontend::Phase::Menu, state); REQUIRE(changed);
	CHECK(Find(changed.Value(), state.focused).world_bounds.min.z > Find(base.Value(), state.focused).world_bounds.min.z);
	const auto &footer = Find(changed.Value(), 102); CHECK(footer.kind == UiControlKind::Decoration);
	CHECK(changed.Value().meshes[footer.mesh_index].descriptor.positions.size() == 24);
	CHECK(base.Value().meshes[Find(base.Value(), 102).mesh_index].descriptor.positions.size() == 56);
}
TEST_CASE("W36-005 authored bevels keep eight logical units instead of stretching with panel")
{
	const auto pack = Pack(); const auto text = LiteralText();
	for (const Backend::SurfaceExtent extent : {Backend::SurfaceExtent{640, 400, 640, 400}, {1280, 800, 2560, 1600}}) {
		const auto result = MenuPresenter(pack, text, extent, STAMP).Present(Frontend::Phase::Menu, MenuState{}); REQUIRE(result);
		for (uint32_t id : {100, 200, 202}) {
			const auto &element = Find(result.Value(), id); const auto matrix = Scene::BuildObjectMatrix(element.transform); REQUIRE(matrix);
			const auto &mesh = result.Value().meshes[element.mesh_index].descriptor;
			for (unsigned axis : {0, 1}) {
				std::vector<float> values;
				for (const auto p : mesh.positions) { const auto world = Scene::TransformPoint(*matrix, p); REQUIRE(world); values.push_back(axis == 0 ? world->x : world->y); }
				std::sort(values.begin(), values.end()); values.erase(std::unique(values.begin(), values.end()), values.end()); REQUIRE(values.size() > 2);
				CHECK(values[1] - values.front() == Approx(8).margin(0.001));
				CHECK(values.back() - values[values.size() - 2] == Approx(8).margin(0.001));
			}
		}
	}
}

#if defined(WORLD3D_V2_MENU_GPU_TEST)
#import <Cocoa/Cocoa.h>
#include "../video/cocoa/cocoa_v.h"
#include "../video/cocoa/world3d_frontend.h"
#include "../world3d/frontend/render_guard.h"
#include "../fontcache.h"
#include "../language.h"
#include "../strings_func.h"
#include "../openttd.h"
#include <atomic>
namespace {
struct MenuReport { bool ran = false, english = false, czech = false; uint64_t presents = 0; size_t foreground = 0; std::string error; };
void Need(bool value, const std::string &error) { if (!value) throw std::runtime_error(error); }
template <typename T> void NeedResult(const T &result) { if (!result) throw std::runtime_error(result.GetError().Message()); }
void SaveMenu(std::vector<uint8_t> &pixels, World3DRuntimeExtent extent, const char *filename)
{
	const auto target = std::filesystem::path(std::getenv("TMPDIR")).parent_path() / filename;
	unsigned char *planes[5]{pixels.data(), nullptr, nullptr, nullptr, nullptr};
	NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:planes pixelsWide:extent.width pixelsHigh:extent.height
		bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
		bitmapFormat:NSBitmapFormatAlphaNonpremultiplied bytesPerRow:extent.width * 4 bitsPerPixel:32];
	Need(bitmap != nil, "menu bitmap allocation failed");
	NSData *png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
	const bool saved = png != nil && [png writeToFile:[NSString stringWithUTF8String:target.c_str()] atomically:YES];
	[bitmap release]; Need(saved, "actual menu capture write failed");
}
void RenderMenu(MenuReport &report)
{
	NativeTextSource source; const auto pack = Pack();
	auto *driver = static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance()); auto &frontend = *driver->world3d_frontend;
	std::string menu_error; Need(frontend.SetMenuVisible(false, menu_error), menu_error);
	Backend::LifecycleGuard lifecycle; lifecycle.Completed(Backend::LifecycleCall::Initialize); Backend::RenderThreadGuard thread; thread.Claim();
	auto &owner = frontend.Resources(); Backend::MeshResources meshes(lifecycle, thread, &owner); Backend::MaterialResources materials(lifecycle, thread, &owner);
	Backend::ObjectResources objects(lifecycle, thread, meshes, materials, &owner); UiSceneResources resources(meshes, materials, objects, owner);
	const auto *old_language = _current_language;
	for (int locale = 0; locale < 2; ++locale) {
		const auto iso = locale == 0 ? "en_GB" : "cs_CZ";
		const auto found = std::find_if(_languages.begin(), _languages.end(), [&](const auto &item) { return std::string_view(item.isocode) == iso; });
		Need(found != _languages.end() && ReadLanguagePack(&*found), "native menu locale unavailable");
		std::map<StringID, TextRun> text;
		for (auto id : MenuPresenter::RequiredTextIds()) { const auto copied = source.Localized(id, FontSize::Normal); NeedResult(copied); text.emplace(id, copied.Value()); }
		Need(text.size() >= 10, "menu required localized labels not implemented");
		bool label = false; for (const auto &[id, run] : text) label |= run.text == (locale == 0 ? "Landscape preview" : "Náhled krajiny");
		if (locale == 0) report.english = label; else report.czech = label;
		MenuState state;
		if (locale == 1) { state.focused = MenuControlId(MenuChoice::Settings); state.hovered = MenuControlId(MenuChoice::Load); }
		const auto extent = frontend.Lifecycle().Extent();
		const Frontend::SceneStamp stamp{frontend.Lifecycle().Stamp().surface_generation, uint64_t(30 + locale), 0};
		const auto scene = MenuPresenter(pack, text, extent, stamp).Present(Frontend::Phase::Menu, state); NeedResult(scene);
		NeedResult(resources.Replace(scene.Value())); std::string error; Need(frontend.PublishScene(stamp.scene_revision, 0, error), error);
		const auto &v = scene.Value().view;
		const World3DRuntimeCamera camera{stamp.surface_generation, {v.position.x, v.position.y, v.position.z}, {v.target.x, v.target.y, v.target.z},
			v.vertical_fov, v.near_plane, v.far_plane, {0, 0, extent.logical_width, extent.logical_height}, {0, 0, extent.drawable_width, extent.drawable_height}};
		Need(frontend.SetCamera(camera, error), error); Need(frontend.QueueUiScene(std::make_shared<UiScene>(scene.Value()), error), error); Need(frontend.Present(error), error);
		std::vector<uint8_t> pixels; World3DRuntimeExtent size{}; Need(owner.ReadbackRGBA8(pixels, size, error), error);
		for (size_t i = 0; i < pixels.size(); i += 4) if (pixels[i] > 210 && pixels[i + 1] > 210 && pixels[i + 2] > 210) ++report.foreground;
		SaveMenu(pixels, size, locale == 0 ? "menu-en.png" : "menu-cs-feedback.png");
		World3DRuntimeFrameWitness witness{}; Need(owner.GetLastPresentWitness(witness, error), error);
		Need(witness.engine == 1 && witness.native_windows == 1 && witness.upload_sequence == 0 && witness.overlay_identity == 0, "menu resource/Classic ownership drift");
		report.presents = witness.present_sequence;
	}
	Need(old_language != nullptr && ReadLanguagePack(old_language), "menu locale restore failed"); NeedResult(resources.Clear());
}
}
TEST_CASE("native W36-005 original localized menu meshes render on actual Metal", "[.world3d-native]")
{
	const char *scratch = std::getenv("TMPDIR"); REQUIRE(scratch); MenuReport report;
	std::vector<std::string> values{[NSBundle.mainBundle.executablePath fileSystemRepresentation], "-x", "-Q", "-c", std::string(scratch) + "/menu.cfg",
		"-r", "800x600", "-v", "cocoa:no_threads", "-b", "32bpp-simple", "-s", "null", "-m", "null", "-I", "OpenGFX", "-S", "NoSound", "-M", "NoMusic"};
	std::vector<std::string_view> arguments; for (const auto &value : values) arguments.push_back(value);
	std::atomic<bool> done{false};
	std::thread observer([&] {
		while (!done.load()) {
			if (Frontend::ProcessRenderGuard().Trace().native_presents >= 3) {
				VideoDriver::GetInstance()->QueueOnMainThread([&] {
					report.ran = true;
					try { RenderMenu(report); } catch (const std::exception &e) { report.error = e.what(); }
					HandleExitGameRequest();
				}); return;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
	});
	const int result = openttd_main(arguments); done.store(true); observer.join(); INFO(report.error);
	CHECK(result == 0); REQUIRE(report.ran); REQUIRE(report.error.empty());
	CHECK(report.english); CHECK(report.czech); CHECK(report.foreground > 2000); CHECK(report.presents >= 5);
	CHECK(Frontend::ProcessRenderGuard().ValidateNativeRun()); CHECK(FontCache::Get(FontSize::Normal) == nullptr);
}
#endif
