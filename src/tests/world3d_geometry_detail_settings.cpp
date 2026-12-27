/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file world3d_geometry_detail_settings.cpp Local geometry selection and presentation invalidation. */

#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../settings_internal.h"
#include "../settings_type.h"
#include "../settingentry_gui.h"
#include "../ini_type.h"
#include "../table/strings.h"
#include "../world3d/backend/config.h"
#include "../world3d/snapshot/openttd_presentation_events.h"
#include "../world3d/snapshot/snapshot_builder.h"

using namespace World3D::Snapshot;

namespace {
class GeometrySettingsWorld final : public WorldSource {
public:
	uint32_t Width() const override { return 16; }
	uint32_t Height() const override { return 16; }
	uint64_t Revision() const override { return 1; }
	ChunkSnapshot ReadChunk(ChunkAddress) const override { return {}; }
	EntitySnapshot ReadEntities() const override { return {}; }
};
}

TEST_CASE("Geometry detail setting remains client-local and roundtrips every choice")
{
	const auto *setting = GetSettingFromName("gui.world3d_geometry_detail");
	REQUIRE(setting != nullptr);
	const auto *integer = setting->AsIntSetting();
	const int32_t original = integer->Read(nullptr);
	struct Restore {
		const IntSettingDesc *setting;
		int32_t value;
		~Restore() { this->setting->MakeValueValidAndWrite(nullptr, this->value); }
	} restore{integer, original};
	CHECK(setting->flags.Test(SettingFlag::NotInSave));
	CHECK(setting->flags.Test(SettingFlag::NoNetworkSync));
	CHECK(setting->flags.Test(SettingFlag::GuiDropdown));
	CHECK_FALSE(setting->flags.Test(SettingFlag::NotInConfig));
	setting->ResetToDefault(nullptr);
	CHECK(integer->Read(nullptr) == 1);
	CHECK(ClientSettings{}.gui.world3d_geometry_detail == 1);
	for (int32_t choice : {0, 1, 2, 3}) {
		integer->MakeValueValidAndWrite(nullptr, choice);
		CHECK(integer->Read(nullptr) == choice);
		IniItem item("world3d_geometry_detail");
		item.SetValue(setting->FormatValue(nullptr));
		setting->ResetToDefault(nullptr);
		setting->ParseValue(&item, nullptr);
		CHECK(integer->Read(nullptr) == choice);
	}
	integer->MakeValueValidAndWrite(nullptr, -1);
	CHECK(integer->Read(nullptr) == 1);
	integer->MakeValueValidAndWrite(nullptr, 4);
	CHECK(integer->Read(nullptr) == 1);
}

TEST_CASE("Geometry detail graphics menu initializes and exposes all dropdown values")
{
	/* Exercise the same tree initialization as opening the native settings window. */
	auto &tree = GetSettingsTree();
	SettingsPage *graphics = nullptr;
	for (auto *entry : tree.entries) {
		auto *page = dynamic_cast<SettingsPage *>(entry);
		if (page != nullptr && page->title == STR_CONFIG_SETTING_GRAPHICS) graphics = page;
	}
	REQUIRE(graphics != nullptr);
	SettingEntry *geometry = nullptr;
	for (auto *entry : graphics->entries) {
		auto *setting = dynamic_cast<SettingEntry *>(entry);
		if (setting != nullptr && setting->name == "gui.world3d_geometry_detail") geometry = setting;
	}
	REQUIRE(geometry != nullptr);
	REQUIRE(geometry->setting != nullptr);
	const auto *descriptor = geometry->setting;
	CHECK(descriptor->cat & SC_BASIC_LIST);
	CHECK(descriptor->flags.Test(SettingFlag::GuiDropdown));
	const auto [minimum, maximum] = descriptor->GetRange();
	CHECK(minimum == 0);
	CHECK(maximum == 3);
	const StringID labels[]{STR_CONFIG_SETTING_WORLD3D_GEOMETRY_DETAIL_LOW,
		STR_CONFIG_SETTING_WORLD3D_GEOMETRY_DETAIL_MEDIUM,
		STR_CONFIG_SETTING_WORLD3D_GEOMETRY_DETAIL_HIGH,
		STR_CONFIG_SETTING_WORLD3D_GEOMETRY_DETAIL_ULTRA_HIGH};
	for (int32_t value = 0; value < 4; ++value) {
		/* These exact parameters are consumed by the original dropdown renderer. */
		const auto [label, parameter] = descriptor->GetValueParams(value);
		REQUIRE(std::holds_alternative<uint64_t>(label.data));
		CHECK(std::get<uint64_t>(label.data) == labels[value].base());
		REQUIRE(std::holds_alternative<uint64_t>(parameter.data));
		CHECK(std::get<uint64_t>(parameter.data) == value);
	}
}

TEST_CASE("Geometry detail changes remesh without renderer quality reconfiguration")
{
	const auto *setting = GetSettingFromName("gui.world3d_geometry_detail");
	REQUIRE(setting != nullptr);
	const auto *integer = setting->AsIntSetting();
	const int32_t original = integer->Read(nullptr);
	struct Restore {
		const IntSettingDesc *setting;
		int32_t value;
		~Restore() { this->setting->MakeValueValidAndWrite(nullptr, this->value); }
	} restore{integer, original};
	World3D::Backend::RendererConfig config;
	OpenTTDPresentationEvents source;
	integer->MakeValueValidAndWrite(nullptr, 3);
	const auto baseline = source.Capture(config);
	REQUIRE(baseline.admitted);
	CHECK(baseline.events.empty());
	CHECK(baseline.state.voxel_detail == 3);
	SnapshotBuilder builder;
	GeometrySettingsWorld world;
	const auto first = builder.BuildAfterTick(world, {}, {}, baseline.state, 1, {17, true, 100});
	REQUIRE(first);
	for (int32_t choice : {0, 1, 2, 3}) {
		integer->MakeValueValidAndWrite(nullptr, choice);
		const auto changed = source.Capture(config);
		REQUIRE(changed.admitted);
		REQUIRE(changed.events.size() == 1);
		CHECK(changed.events[0].setting == PresentationSetting::Quality);
		CHECK(changed.events[0].invalidation == PresentationInvalidation::Remesh);
		CHECK(changed.state.voxel_detail == choice);
		CHECK(changed.state.quality == baseline.state.quality);
		CHECK(changed.state.msaa == baseline.state.msaa);
		CHECK(changed.state.anisotropy == baseline.state.anisotropy);
		CHECK(source.Capture(config).events.empty());
		const auto published = builder.BuildAfterTick(world, {}, {}, changed.state, 1, {17, true, 100});
		REQUIRE(published);
		CHECK(published->presentation->voxel_detail == choice);
		CHECK(published->timing.paused);
		CHECK(published->timing.tick == first->timing.tick);
		CHECK(published->chunks == first->chunks);
		CHECK_FALSE(builder.BuildAfterTick(world, {}, {}, changed.state, 1, {17, true, 100}));
	}
	CHECK(first->presentation->voxel_detail == 3);
}
