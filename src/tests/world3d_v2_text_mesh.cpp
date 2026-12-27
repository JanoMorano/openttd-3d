/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/ui/text_mesh.h"
#include "../blitter/32bpp_simple.hpp"
#include "../spritecache.h"
#include "../fontcache.h"
using namespace World3D;
using namespace World3D::UI;
namespace {
TextRun LiteralRun()
{
	TextRun run{"L", 20, 10, {}}; GlyphCoverage glyph;
	glyph.glyph_id = 77; glyph.left = 10; glyph.right = 15; glyph.top = 2; glyph.advance = 5;
	glyph.x_offset = -1; glyph.y_offset = 1; glyph.width = 3; glyph.height = 2;
	glyph.alpha = {255, 255, 0, 0, 255, 0}; run.glyphs.push_back(glyph); return run;
}
}
TEST_CASE("W36-003 face source alpha excludes native shadows without drawing")
{
	SpriteLoader::SpriteCollection collection; auto &source = collection[ZoomLevel::Min];
	source.AllocateData(ZoomLevel::Min, 3); source.width = 3; source.height = 1; source.x_offs = -1; source.y_offs = 2;
	source.colours = SpriteComponent::Palette; source.colours.Set(SpriteComponent::Alpha);
	source.data[0].m = 1; source.data[0].a = 173;
	source.data[1].m = 2; source.data[1].a = 255;
	source.data[2].m = 0; source.data[2].a = 0;
	Blitter_32bppSimple blitter; UniquePtrSpriteAllocator allocator;
	const auto *encoded = blitter.Encode(SpriteType::Font, collection, allocator); REQUIRE(encoded);
	const auto alpha = blitter.CopyFontFaceAlpha(*encoded);
	CHECK(alpha == std::vector<uint8_t>{173, 0, 0});
}
TEST_CASE("W36-003 three occupied glyph cells form a closed offset L volume")
{
	const auto result = BuildTextMesh(LiteralRun(), 2, 3); REQUIRE(result); REQUIRE(result.Value().mesh);
	const auto &mesh = *result.Value().mesh;
	CHECK(result.Value().width == 40); CHECK(result.Value().height == 20);
	CHECK(mesh.positions.size() == 56); CHECK(mesh.indices.size() == 84);
	CHECK(mesh.bounds.min.x == 18); CHECK(mesh.bounds.max.x == 22);
	CHECK(mesh.bounds.min.y == 10); CHECK(mesh.bounds.max.y == 14);
	CHECK(mesh.bounds.min.z == 0); CHECK(mesh.bounds.max.z == 3);
	CHECK(Scene::ValidateMeshDescriptor(mesh));
}
TEST_CASE("W36-003 whitespace keeps native advances without fake geometry")
{
	auto run = LiteralRun(); std::fill(run.glyphs[0].alpha.begin(), run.glyphs[0].alpha.end(), 0);
	const auto result = BuildTextMesh(run, 1, 2); REQUIRE(result);
	CHECK(result.Value().width == 20); CHECK(result.Value().height == 10); CHECK_FALSE(result.Value().mesh);
	const auto empty = BuildTextMesh({}, 1, 2); REQUIRE(empty); CHECK_FALSE(empty.Value().mesh);
}
TEST_CASE("W36-003 invalid copied coverage and scales reject without font access")
{
	for (const auto &mutate : std::vector<std::function<void(TextRun &)>>{
		[](auto &r) { r.glyphs[0].alpha.pop_back(); }, [](auto &r) { r.glyphs[0].width = 0; },
		[](auto &r) { r.glyphs[0].width = 257; }, [](auto &r) { r.width = 999999; }}) {
		auto run = LiteralRun(); mutate(run); CHECK_FALSE(BuildTextMesh(run, 1, 2));
	}
	CHECK_FALSE(BuildTextMesh(LiteralRun(), 0, 2)); CHECK_FALSE(BuildTextMesh(LiteralRun(), 1, 0));
	CHECK_FALSE(BuildTextMesh(LiteralRun(), INFINITY, 2)); CHECK_FALSE(BuildTextMesh(LiteralRun(), 1, 2, {2, 1, 1, 1}));
}
TEST_CASE("W36-003 native copy rejects foreign threads while owned mesh values work there")
{
	NativeTextSource source; bool copy_rejected = false, localized_rejected = false, mesh_ok = false;
	const auto run = LiteralRun();
	std::thread worker([&] {
		const auto copy = source.Copy("Nová hra", FontSize::Normal); copy_rejected = !copy && copy.GetError().Category() == Backend::ErrorCategory::Internal;
		const auto label = source.Localized(INVALID_STRING_ID, FontSize::Normal); localized_rejected = !label && label.GetError().Category() == Backend::ErrorCategory::Internal;
		const auto built = BuildTextMesh(run, 1, 2); mesh_ok = built && built.Value().mesh.has_value();
	}); worker.join(); CHECK(copy_rejected); CHECK(localized_rejected); CHECK(mesh_ok);
}

#if defined(WORLD3D_V2_TEXT_GPU_TEST)
#import <Cocoa/Cocoa.h>
#include "../openttd.h"
#include "../language.h"
#include "../gfx_layout.h"
#include "../strings_func.h"
#include "../table/strings.h"
#include "../video/cocoa/cocoa_v.h"
#include "../world3d/frontend/render_guard.h"
#include "../world3d/ui/scene.h"
#include <fstream>
namespace {
struct NativeReport {
	bool ran = false, same_native = true, foreign_rejected = false, missing_visible = false;
	std::string error;
	std::vector<TextRun> copies;
	uint64_t rendered = 0;
	size_t foreground = 0;
};
void Need(bool condition, const std::string &error) { if (!condition) throw std::runtime_error(error); }
template <typename T> void NeedResult(const T &value) { Need(bool(value), value ? "" : value.GetError().Message()); }
void CheckNativeFields(const std::string &text, const TextRun &copy, NativeReport &report)
{
	Layouter expected(text); const auto bounds = expected.GetBounds();
	report.same_native &= copy.text == text && copy.width == bounds.width && copy.height == bounds.height;
	size_t index = 0; int line_top = 0;
	auto *blitter = static_cast<Blitter_32bppSimple *>(BlitterFactory::GetCurrentBlitter());
	for (const auto *line : expected) {
		for (size_t r = 0; r < line->CountRuns(); ++r) {
			const auto &run = line->GetVisualRun(r); auto *font = &run.GetFont().GetFontCache();
			for (size_t i = 0; i < run.GetGlyphCount(); ++i, ++index) {
				if (index >= copy.glyphs.size()) { report.same_native = false; return; }
				const auto id = run.GetGlyphs()[i]; const auto &p = run.GetPositions()[i]; const auto &g = copy.glyphs[index];
				report.same_native &= g.glyph_id == id && g.left == p.left && g.right == p.right && g.top == p.top + line_top &&
					g.font_size == uint8_t(font->GetSize()) && g.font_name == font->GetFontName() && g.source_index == run.GetGlyphToCharMap()[i];
				if (id == 0xFFFF) continue;
				const auto *sprite = font->GetGlyph(id);
				report.same_native &= g.advance == font->GetGlyphWidth(id) && g.width == sprite->width && g.height == sprite->height &&
					g.x_offset == sprite->x_offs && g.y_offset == sprite->y_offs && g.alpha == blitter->CopyFontFaceAlpha(*sprite);
			}
		}
		line_top += line->GetLeading();
	}
	report.same_native &= index == copy.glyphs.size();
}
void SaveTextCapture(std::vector<uint8_t> &pixels, World3DRuntimeExtent extent)
{
	const auto target = std::filesystem::path(std::getenv("TMPDIR")).parent_path() / "text.png";
	unsigned char *planes[5]{pixels.data(), nullptr, nullptr, nullptr, nullptr};
	NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:planes pixelsWide:extent.width pixelsHigh:extent.height
		bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
		bitmapFormat:NSBitmapFormatAlphaNonpremultiplied bytesPerRow:extent.width * 4 bitsPerPixel:32];
	Need(bitmap != nil, "text bitmap allocation failed");
	NSData *png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
	const bool saved = png != nil && [png writeToFile:[NSString stringWithUTF8String:target.c_str()] atomically:YES];
	[bitmap release]; Need(saved, "actual text capture write failed");
}
void CaptureAndRender(NativeReport &report)
{
	NativeTextSource source;
	const auto *old_language = _current_language;
	const auto language = [&](const char *iso) {
		const auto found = std::find_if(_languages.begin(), _languages.end(), [&](const auto &item) { return std::string_view(item.isocode) == iso; });
		Need(found != _languages.end() && ReadLanguagePack(&*found), "native language unavailable");
	};
	language("en_GB"); const auto english = source.Localized(STR_V2_M1_NEW_GAME, FontSize::Normal); NeedResult(english);
	Need(english.Value().text == "New game", "English localized label mismatch"); CheckNativeFields(english.Value().text, english.Value(), report);
	language("cs_CZ");
	const auto localized = source.Localized(STR_V2_M1_NEW_GAME, FontSize::Normal); NeedResult(localized);
	Need(localized.Value().text == "Nová hra", "Czech localized label mismatch"); CheckNativeFields(localized.Value().text, localized.Value(), report);
	const auto settings = source.Localized(STR_V2_M1_SETTINGS, FontSize::Normal); NeedResult(settings); Need(settings.Value().text == "Nastavení", "Czech settings mismatch");
	for (const auto text : {"New game", "Nová hra", "Nastavení", "Příliš žluťoučký kůň", "202512", "Missing: \u0378"}) {
		const auto copied = source.Copy(text, FontSize::Normal); NeedResult(copied); CheckNativeFields(text, copied.Value(), report);
		report.copies.push_back(copied.Value());
	}
	auto *native_font = FontCache::Get(FontSize::Normal);
	for (const char32_t c : std::u32string_view(U"Příliš žluťoučký kůň")) Need(native_font->MapCharToGlyph(c, false) != 0, "Czech reference glyph missing");
	const bool unavailable = native_font->MapCharToGlyph(0x0378, false) == 0;
	const auto &replacement = report.copies.back().glyphs.back();
	report.missing_visible = unavailable && std::any_of(replacement.alpha.begin(), replacement.alpha.end(), [](auto a) { return a != 0; });
	std::printf("W36-003 missing_U0378=%d native_substitute=%u font=%s\n", unavailable, replacement.glyph_id, replacement.font_name.c_str());
	std::thread worker([&] { report.foreign_rejected = !source.Copy("No worker FontCache access", FontSize::Normal); }); worker.join();
	Need(old_language != nullptr && ReadLanguagePack(old_language), "native language restore failed");
	auto *driver = static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance()); auto &frontend = *driver->world3d_frontend;
	std::string menu_error; Need(frontend.SetMenuVisible(false, menu_error), menu_error);
	const auto extent = frontend.Lifecycle().Extent(); const auto stamp = Frontend::SceneStamp{frontend.Lifecycle().Stamp().surface_generation, 13, 0};
	const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
	std::ifstream input(root / "build/v2/W36-003/menu.pack.json"); Need(input.good(), "compiled text fixture pack absent");
	const auto pack = ReadUiVoxelPack(std::string{std::istreambuf_iterator<char>(input), {}}); NeedResult(pack);
	const std::array<UiControl, 1> controls{{{1, "panel", {UiAnchor::TopLeft, 20, 20, float(extent.logical_width - 40), float(extent.logical_height - 40), 0, 12}}}};
	const auto built = BuildUiScene(pack.Value(), extent, stamp, controls); NeedResult(built); auto scene = built.Value();
	float pixel_size = 2;
	for (const auto &copy : report.copies) {
		if (copy.width != 0) pixel_size = std::min(pixel_size, float(extent.logical_width - 180) / copy.width);
		if (copy.height != 0) pixel_size = std::min(pixel_size, 48.0f / copy.height);
	}
	for (size_t i = 0; i < report.copies.size(); ++i) {
		const auto text = BuildTextMesh(report.copies[i], pixel_size, 3); NeedResult(text); Need(text.Value().mesh.has_value(), "native text produced no geometry");
		const auto &mesh = *text.Value().mesh; const auto mesh_index = scene.meshes.size();
		scene.meshes.push_back({"text_" + std::to_string(i), mesh});
		Scene::RenderTransform transform; transform.translation = {90, float(extent.logical_height) - 164 - float(i) * 64, 18};
		const auto bounds = Scene::BuildRenderBounds(mesh.bounds, transform); Need(bounds.has_value(), "native text bounds invalid");
		scene.elements.push_back({uint32_t(100 + i), mesh_index, {}, transform, bounds->world, {}, false, false, false});
	}
	Backend::LifecycleGuard lifecycle; lifecycle.Completed(Backend::LifecycleCall::Initialize); Backend::RenderThreadGuard thread; thread.Claim();
	auto &owner = frontend.Resources(); Backend::MeshResources meshes(lifecycle, thread, &owner); Backend::MaterialResources materials(lifecycle, thread, &owner);
	Backend::ObjectResources objects(lifecycle, thread, meshes, materials, &owner); UiSceneResources resources(meshes, materials, objects, owner);
	NeedResult(resources.Replace(scene)); std::string error; Need(frontend.PublishScene(13, 0, error), error);
	const auto &v = scene.view;
	const World3DRuntimeCamera camera{stamp.surface_generation, {v.position.x, v.position.y, v.position.z}, {v.target.x, v.target.y, v.target.z},
		v.vertical_fov, v.near_plane, v.far_plane, {0, 0, extent.logical_width, extent.logical_height}, {0, 0, extent.drawable_width, extent.drawable_height}};
	Need(frontend.SetCamera(camera, error), error); Need(frontend.Present(error), error);
	std::vector<uint8_t> pixels; World3DRuntimeExtent size{}; Need(owner.ReadbackRGBA8(pixels, size, error), error);
	for (size_t i = 0; i < pixels.size(); i += 4) if (pixels[i] > 210 && pixels[i + 1] > 210 && pixels[i + 2] > 210) ++report.foreground;
	SaveTextCapture(pixels, size); World3DRuntimeFrameWitness witness{}; Need(owner.GetLastPresentWitness(witness, error), error);
	Need(witness.engine == 1 && witness.native_windows == 1 && witness.upload_sequence == 0, "text resource ownership/Classic upload drift");
	report.rendered = witness.present_sequence; NeedResult(resources.Clear());
}
}
TEST_CASE("native W36-003 original fonts localized glyphs and Metal text", "[.world3d-native]")
{
	const char *scratch = std::getenv("TMPDIR"); REQUIRE(scratch); NativeReport report;
	std::vector<std::string> values{[NSBundle.mainBundle.executablePath fileSystemRepresentation], "-x", "-Q", "-c", std::string(scratch) + "/text.cfg",
		"-r", "800x600", "-v", "cocoa:no_threads", "-b", "32bpp-simple", "-s", "null", "-m", "null", "-I", "OpenGFX", "-S", "NoSound", "-M", "NoMusic"};
	std::vector<std::string_view> arguments; for (const auto &v : values) arguments.push_back(v);
	std::atomic<bool> done{false};
	std::thread observer([&] {
		while (!done.load()) {
			if (Frontend::ProcessRenderGuard().Trace().native_presents >= 3) {
				VideoDriver::GetInstance()->QueueOnMainThread([&] {
					report.ran = true;
					try { CaptureAndRender(report); } catch (const std::exception &e) { report.error = e.what(); }
					HandleExitGameRequest();
				}); return;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
	});
	const int result = openttd_main(arguments); done.store(true); observer.join(); INFO(report.error);
	CHECK(result == 0); REQUIRE(report.ran); REQUIRE(report.error.empty());
	CHECK(report.same_native); CHECK(report.foreign_rejected); CHECK(report.missing_visible);
	CHECK(report.foreground > 1000); CHECK(report.rendered >= 4); CHECK(Frontend::ProcessRenderGuard().ValidateNativeRun());
	CHECK(FontCache::Get(FontSize::Normal) == nullptr);
	for (const auto &copy : report.copies) { const auto mesh = BuildTextMesh(copy, 2, 3); REQUIRE(mesh); REQUIRE(mesh.Value().mesh); CHECK(mesh.Value().mesh->bounds.max.z == 3); }
}
#endif
