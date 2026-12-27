/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file world3d_picture_quality.cpp 32-bit pictures of the models, clouds and their settings. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../video/cocoa/world3d_texture_bridge_codec.h"
#include "../world3d/content/catalog_pack.h"
#include "../world3d/frontend/cloud_presenter.h"
#include "../world3d/frontend/sun_light.h"
#include "../world3d/frontend/title_presenter.h"
#include "../world3d/frontend/title_letters.h"
#include "../video/cocoa/world3d_light_groups.h"
#include "../world3d/frontend/effect_volume.h"
#include "../world3d/scene/indexed_coverage.h"
#include "../settings_type.h"
#include "../settings_internal.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include "../safeguards.h"

using namespace World3D;

static Scene::TextureDescriptor SmallPicture()
{
	Scene::TextureDescriptor picture{16, 8, Scene::TextureFormat::BC3_sRGB, {}, 2};
	picture.bytes.resize(16 * 8 + 8 * 4);
	for (size_t i = 0; i < picture.bytes.size(); ++i) picture.bytes[i] = uint8_t(i);
	return picture;
}

TEST_CASE("32-bit pictures carry whole blocks in every step and pass the bridge unchanged")
{
	auto picture = SmallPicture();
	CHECK(Scene::ValidateTextureDescriptor(picture));
	const auto wire = World3DTextureToWire(picture, 5);
	const auto copy = World3DCopyTextureFromWire(wire, 5);
	REQUIRE(copy);
	CHECK(copy.Value().steps == 2);
	CHECK(copy.Value().bytes == picture.bytes);
	picture.steps = 3; // The third step would be two texels high.
	CHECK_FALSE(Scene::ValidateTextureDescriptor(picture));
	picture = SmallPicture(); picture.bytes.pop_back();
	CHECK_FALSE(Scene::ValidateTextureDescriptor(picture));
	CHECK_FALSE(World3DCopyTextureFromWire(World3DTextureToWire(picture, 5), 5));
	Scene::TextureDescriptor plain{4, 4, Scene::TextureFormat::R8_UNorm, std::vector<uint8_t>(16), 2};
	CHECK_FALSE(Scene::ValidateTextureDescriptor(plain));
}

TEST_CASE("32-bit pictures are read at the wanted size")
{
	const auto path = std::filesystem::temp_directory_path() / "world3d-picture-test.tex";
	const auto picture = SmallPicture();
	uint64_t digest = 14695981039346656037ULL;
	for (size_t at = 0; at < picture.bytes.size(); at += 8) {
		uint64_t word;
		std::copy_n(picture.bytes.data() + at, 8, reinterpret_cast<uint8_t *>(&word));
		digest = (digest ^ word) * 1099511628211ULL;
	}
	const auto write = [&](uint64_t sum, size_t length) {
		std::ofstream file(path, std::ios::binary);
		const uint32_t head[]{16, 8, 2, 0};
		file.write("W3DTEX01", 8);
		file.write(reinterpret_cast<const char *>(head), sizeof(head));
		file.write(reinterpret_cast<const char *>(&sum), sizeof(sum));
		file.write(reinterpret_cast<const char *>(picture.bytes.data()), std::streamsize(length));
	};
	write(digest, picture.bytes.size());
	const auto whole = Content::ReadCatalogPictures(path, 0), half = Content::ReadCatalogPictures(path, 1);
	REQUIRE(whole); REQUIRE(half);
	CHECK(whole.Value().bytes == picture.bytes);
	CHECK((half.Value().width == 8 && half.Value().height == 4 && half.Value().steps == 1));
	CHECK(std::equal(half.Value().bytes.begin(), half.Value().bytes.end(), picture.bytes.begin() + 128, picture.bytes.end()));
	CHECK_FALSE(Content::ReadCatalogPictures(path, 2));
	write(digest + 1, picture.bytes.size());
	CHECK_FALSE(Content::ReadCatalogPictures(path, 0));
	write(digest, picture.bytes.size() - 1);
	CHECK_FALSE(Content::ReadCatalogPictures(path, 0));
	std::filesystem::remove(path);
}

TEST_CASE("Clouds drift without jumps and stay in their own part of the sky")
{
	const auto before = Frontend::SkyClouds(1000, 256, 256, 170, 512, 512), after = Frontend::SkyClouds(1000.1, 256, 256, 170, 512, 512);
	CHECK(before.size() > 20);
	CHECK(before.size() < 90);
	for (const auto &cloud : before) {
		CHECK((cloud.x >= 0 && cloud.x <= 512 && cloud.z >= 0 && cloud.z <= 512 && cloud.shape < 6));
		if (std::abs(cloud.x - 256) > 169 || std::abs(cloud.z - 256) > 169) continue; // Leaves or enters just now.
		CHECK(std::ranges::any_of(after, [&](const auto &next) { return std::abs(next.x - cloud.x - .035f) < .002f && std::abs(next.z - cloud.z - .013125f) < .002f && next.size == cloud.size; }));
	}
	for (unsigned shape = 0; shape < 6; ++shape) {
		const auto mesh = Frontend::BuildSkyCloud(shape);
		REQUIRE(Scene::ValidateMeshDescriptor(*mesh));
		CHECK(std::hypot(std::max(-mesh->bounds.min.x, mesh->bounds.max.x), std::max(-mesh->bounds.min.z, mesh->bounds.max.z)) < 11);
	}
}

TEST_CASE("The shadow map covers the ground in front of the camera and stands still while it moves")
{
	const auto area = Frontend::FitShadowArea({50, 12, 60}, {50, 0, 50}, 45, 1.5f);
	REQUIRE(area);
	CHECK(std::hypot(area->centre.x - 50, area->centre.z - 50) < area->half);
	const auto moved = Frontend::FitShadowArea({53, 12, 61}, {53, 0, 51}, 45, 1.5f);
	REQUIRE(moved);
	CHECK(moved->half == area->half);
	const auto far = Frontend::FitShadowArea({50, 48, 90}, {50, 0, 50}, 45, 1.5f);
	REQUIRE(far);
	CHECK(far->half > 2 * area->half);
	CHECK(Frontend::FitShadowArea({50, 12, 50}, {50, 0, 50}, 45, 1.5f)); // Straight down.
	CHECK_FALSE(Frontend::FitShadowArea({50, 1, 60}, {50, 1, 50}, 45, 1.5f)); // The level view of the interface.
	CHECK(std::abs(std::hypot(Frontend::TO_SUN.x, Frontend::TO_SUN.y, Frontend::TO_SUN.z) - 1) < .001f);
}

TEST_CASE("Each choice of shadows adds its own kind of objects")
{
	using enum RenderObjectCategory;
	using Scene::RenderLayer;
	const auto casts = [](uint32_t choice, RenderObjectCategory category, RenderLayer layer) { return (World3DShadowCasters(choice) & World3DLightGroups(category, layer)) != 0; };
	for (uint32_t choice = 0; choice <= 3; ++choice) {
		CAPTURE(choice);
		for (const auto building : {House, Station, Industry, Object, Tile}) CHECK(casts(choice, building, RenderLayer::OpaqueObjects) == (choice >= 1));
		CHECK(casts(choice, Vehicle, RenderLayer::OpaqueObjects) == (choice >= 2));
		CHECK(casts(choice, Tile, RenderLayer::Infrastructure) == (choice >= 3));
		CHECK(casts(choice, Tile, RenderLayer::CutoutVegetation) == (choice >= 3));
		CHECK_FALSE(casts(choice, Tile, RenderLayer::Terrain));
		CHECK_FALSE(casts(choice, Effect, RenderLayer::Effects));
	}
}

TEST_CASE("Water mirrors on the level that fills most of the view")
{
	const auto lake = [](float level, uint32_t x, uint32_t tiles) {
		auto mesh = std::make_shared<Landscape::TerrainMesh>();
		for (uint32_t i = 0; i < tiles; ++i) for (const float y : {level, level - .2f}) { // The surface and its bed.
			for (const Vec3 p : {Vec3{float(x + i), y, 0}, Vec3{float(x + i), y, 1}, Vec3{float(x + i + 1), y, 0}}) {
				Landscape::TerrainVertex v;
				v.position = p;
				mesh->indices.push_back(uint32_t(mesh->vertices.size()));
				mesh->vertices.push_back(v);
			}
			mesh->faces.push_back({{}, x + i, 0, false});
		}
		return std::shared_ptr<const Landscape::TerrainMesh>(mesh);
	};
	const std::array water{lake(0, 10, 20), lake(1, 60, 20)};
	Frontend::WaterLevel level;
	CHECK(level.Update(water, {20, 0, 0}) == 0.f);
	CHECK(level.Update(water, {46, 0, 0}) == 0.f); // Nearly even: stays.
	CHECK(level.Update(water, {70, 0, 0}) == 1.f);
	CHECK_FALSE(level.Update({}, {70, 0, 0}));
}

TEST_CASE("Texture quality, shadows, clouds and water reflections are local settings")
{
	CHECK(ClientSettings{}.gui.world3d_texture_quality == 0); // The original stays until the player chooses.
	const auto *quality = GetSettingFromName("gui.world3d_texture_quality");
	REQUIRE(quality != nullptr);
	const auto [low, high] = quality->AsIntSetting()->GetRange();
	CHECK((low == 0 && high == 3));
	CHECK((ClientSettings{}.gui.world3d_shadows == 2 && GetSettingFromName("gui.world3d_shadows")->AsIntSetting()->GetRange() == quality->AsIntSetting()->GetRange()));
	for (const char *name : {"gui.world3d_texture_quality", "gui.world3d_shadows", "gui.world3d_clouds", "gui.world3d_water_reflections"}) {
		CAPTURE(name);
		const auto *setting = GetSettingFromName(name);
		REQUIRE(setting != nullptr);
		CHECK(setting->flags.Test(SettingFlag::NotInSave));
		CHECK(setting->flags.Test(SettingFlag::NoNetworkSync));
	}
}

TEST_CASE("The name of the game stands in its place over the menu from every side") {
	using namespace World3D;
	for(const float yaw:{0.f,45.f,135.f,200.f,300.f})for(const float pitch:{30.f,50.f,75.f}) {
		const CameraDomain domain{{{0,0,0},{100,10,100}},4.f/3};
		CameraState state;state.target={40,0,50};state.yaw=yaw;state.pitch=pitch;state.distance=25;
		const auto camera=BuildCameraMatrices(state,domain);REQUIRE(camera);
		const auto at=Frontend::PlaceTitle(*camera,{.09f,.11f,1.f});REQUIRE(at);
		const auto screen=[&](Vec3 p) { // Local point of the name to the screen, right and down from 0 to 1.
			const auto &q=at->rotation;p={p.x*at->scale.x,p.y*at->scale.y,p.z*at->scale.z};
			const Vec3 t{2*(q.y*p.z-q.z*p.y),2*(q.z*p.x-q.x*p.z),2*(q.x*p.y-q.y*p.x)};
			const Vec3 w{p.x+q.w*t.x+q.y*t.z-q.z*t.y+at->translation.x,p.y+q.w*t.y+q.z*t.x-q.x*t.z+at->translation.y,p.z+q.w*t.z+q.x*t.y-q.y*t.x+at->translation.z};
			const auto &m=camera->view_projection.values;const float d=m[3]*w.x+m[7]*w.y+m[11]*w.z+m[15];REQUIRE(d>0);
			return std::array{.5f+.5f*(m[0]*w.x+m[4]*w.y+m[8]*w.z+m[12])/d,.5f-.5f*(m[1]*w.x+m[5]*w.y+m[9]*w.z+m[13])/d};
		};
		const auto middle=screen({0,0,0}),first=screen({Frontend::TITLE_WIDTH/2,0,0}),last=screen({-Frontend::TITLE_WIDTH/2,0,0}),top=screen({0,.5f,0});
		CHECK(std::abs(middle[0]-.5f)<1e-3f);CHECK(std::abs(middle[1]-.09f)<1e-3f);
		CHECK(first[0]<last[0]);CHECK(std::abs(first[1]-last[1])<1e-3f);CHECK(top[1]<middle[1]);
		CHECK(first[0]>0);CHECK(last[0]<1);CHECK(top[1]>0);
		CHECK(at->translation.y>0);CHECK(at->translation.y<camera->position.y);
	}
}
