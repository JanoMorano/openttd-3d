/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/ui/settings_presenter.h"
#include "../world3d/snapshot/content_hash.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../clear_map.h"
#include "../void_map.h"
#include "../company_base.h"
#include "../settings_type.h"
#include "../core/backup_type.hpp"
#include "../core/random_func.hpp"
#include "../timer/timer_game_calendar.h"
#include "../timer/timer_game_economy.h"
#include "../window_func.h"
using namespace World3D;
using namespace World3D::UI;
namespace {
uint64_t NativeFixtureHash()
{
	Snapshot::ContentHasher hash; hash.Add(Map::SizeX()); hash.Add(Map::SizeY());
	for (auto tile : Map::Iterate()) {
		hash.Add(tile.type()); hash.Add(tile.height()); hash.Add(tile.m1()); hash.Add(tile.m2()); hash.Add(tile.m3()); hash.Add(tile.m4());
		hash.Add(tile.m5()); hash.Add(tile.m6()); hash.Add(tile.m7()); hash.Add(tile.m8());
	}
	hash.Add(_settings_game.game_creation.generation_seed); hash.Add(_settings_game.game_creation.landscape);
	hash.Add(_settings_game.game_creation.map_x); hash.Add(_settings_game.game_creation.map_y); hash.Add(_settings_game.game_creation.world_presentation);
	hash.Add(_settings_game.construction.freeform_edges);
	for (auto value : _random.state) hash.Add(value); for (auto value : _interactive_random.state) hash.Add(value);
	hash.Add(TimerGameCalendar::date.base()); hash.Add(TimerGameCalendar::date_fract); hash.Add(TimerGameCalendar::sub_date_fract);
	hash.Add(TimerGameEconomy::date.base()); hash.Add(TimerGameEconomy::date_fract);
	hash.Add(Company::GetNumItems());
	for (const auto *company : Company::Iterate()) {
		hash.Add(company->index.base()); hash.Add(company->money.base()); hash.Add(company->money_fraction);
		hash.Add(company->current_loan.base()); hash.Add(company->max_loan.base());
	}
	return hash.Value();
}
}
TEST_CASE("W36-007 Apply snapshots valid scale and motion while Cancel restores opening focus")
{
	for (uint8_t scale : {1, 2}) for (bool reduced : {false, true}) for (uint32_t focus : {0, 204, 501}) {
		const PresentationSettings current{scale, reduced}; SettingsPresenter presenter(current, focus);
		presenter.Draft().ui_scale = scale == 1 ? 2 : 1; presenter.Draft().reduced_motion = !reduced;
		const auto applied = presenter.Apply(); REQUIRE(applied); CHECK(presenter.Issue() == SettingsIssue::None);
		CHECK(applied.Value().settings.ui_scale == (scale == 1 ? 2 : 1)); CHECK(applied.Value().settings.reduced_motion == !reduced);
		CHECK(applied.Value().return_focus == focus); CHECK(current.ui_scale == scale); CHECK(current.reduced_motion == reduced);
		const auto canceled = presenter.Cancel(); CHECK(canceled.settings.ui_scale == scale); CHECK(canceled.settings.reduced_motion == reduced); CHECK(canceled.return_focus == focus);
		presenter.Draft().ui_scale = scale; CHECK(applied.Value().settings.ui_scale != presenter.Draft().ui_scale); // Owned result, not alias.
	}
}
TEST_CASE("W36-007 invalid scale fails without clamping or losing Cancel")
{
	for (uint8_t bad : {0, 3, 255}) {
		SettingsPresenter presenter({2, true}, 204); presenter.Draft().ui_scale = bad;
		CHECK(presenter.Issue() == SettingsIssue::UiScale); const auto applied = presenter.Apply(); REQUIRE_FALSE(applied);
		CHECK(applied.GetError().Category() == Backend::ErrorCategory::InvalidData); CHECK(presenter.Draft().ui_scale == bad);
		const auto canceled = presenter.Cancel(); CHECK(canceled.settings.ui_scale == 2); CHECK(canceled.settings.reduced_motion); CHECK(canceled.return_focus == 204);
	}
}
TEST_CASE("W36-007 all visible settings labels and issues have original localization identities")
{
	const auto ids = SettingsPresenter::RequiredTextIds(); REQUIRE(ids.size() >= 14);
	for (auto label : {SettingsLabel::Title, SettingsLabel::Scale, SettingsLabel::ScaleOne, SettingsLabel::ScaleTwo, SettingsLabel::ReducedMotion, SettingsLabel::Yaw, SettingsLabel::Pitch, SettingsLabel::Fov, SettingsLabel::Apply, SettingsLabel::Cancel}) {
		const auto id = SettingsPresenter::Label(label); CHECK(id != INVALID_STRING_ID); CHECK(std::find(ids.begin(), ids.end(), id) != ids.end());
	}
	CHECK(SettingsPresenter::ErrorLabel(SettingsIssue::None) == INVALID_STRING_ID);
	for (auto issue : {SettingsIssue::UiScale, SettingsIssue::Yaw, SettingsIssue::Pitch, SettingsIssue::Fov}) {
		const auto error = SettingsPresenter::ErrorLabel(issue); CHECK(error != INVALID_STRING_ID); CHECK(std::find(ids.begin(), ids.end(), error) != ids.end());
	}
}
TEST_CASE("W36-007 initial numeric camera angles are owned and Cancel restores opening angles")
{
	for (const auto angles : {std::array<float, 3>{0, 20, 25}, {359.5f, 85, 80}, {123.25f, 45.5f, 55.75f}}) {
		SettingsPresenter presenter({}, 204);
		presenter.Draft().initial_yaw = angles[0]; presenter.Draft().initial_pitch = angles[1]; presenter.Draft().initial_fov = angles[2];
		CHECK(presenter.Issue() == SettingsIssue::None); const auto applied = presenter.Apply(); REQUIRE(applied);
		CHECK(applied.Value().settings.initial_yaw == angles[0]); CHECK(applied.Value().settings.initial_pitch == angles[1]); CHECK(applied.Value().settings.initial_fov == angles[2]);
		const auto canceled = presenter.Cancel(); CHECK(canceled.settings.initial_yaw == 225); CHECK(canceled.settings.initial_pitch == 55); CHECK(canceled.settings.initial_fov == 45); CHECK(canceled.return_focus == 204);
		presenter.Draft().initial_yaw = 10; presenter.Draft().initial_pitch = 30; presenter.Draft().initial_fov = 35;
		CHECK(applied.Value().settings.initial_yaw == angles[0]); CHECK(applied.Value().settings.initial_pitch == angles[1]); CHECK(applied.Value().settings.initial_fov == angles[2]);
		SettingsPresenter reopened(applied.Value().settings, 501);
		CHECK(reopened.Cancel().settings.initial_yaw == angles[0]); CHECK(reopened.Cancel().settings.initial_pitch == angles[1]); CHECK(reopened.Cancel().settings.initial_fov == angles[2]);
	}
}
TEST_CASE("W36-007 invalid numeric camera field is reported without clamping and Cancel still works")
{
	const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
	struct InvalidAngle { float PresentationSettings::*field; SettingsIssue issue; float value; };
	for (const auto bad : {InvalidAngle{&PresentationSettings::initial_yaw, SettingsIssue::Yaw, -0.01f},
		{&PresentationSettings::initial_yaw, SettingsIssue::Yaw, 360}, {&PresentationSettings::initial_yaw, SettingsIssue::Yaw, nan}, {&PresentationSettings::initial_yaw, SettingsIssue::Yaw, inf},
		{&PresentationSettings::initial_pitch, SettingsIssue::Pitch, 19.99f}, {&PresentationSettings::initial_pitch, SettingsIssue::Pitch, 85.01f}, {&PresentationSettings::initial_pitch, SettingsIssue::Pitch, nan}, {&PresentationSettings::initial_pitch, SettingsIssue::Pitch, -inf},
		{&PresentationSettings::initial_fov, SettingsIssue::Fov, 24.99f}, {&PresentationSettings::initial_fov, SettingsIssue::Fov, 80.01f}, {&PresentationSettings::initial_fov, SettingsIssue::Fov, nan}, {&PresentationSettings::initial_fov, SettingsIssue::Fov, inf}}) {
		SettingsPresenter presenter({2, true, 90, 60, 50}, 204); presenter.Draft().*bad.field = bad.value;
		CHECK(presenter.Issue() == bad.issue); const auto applied = presenter.Apply(); REQUIRE_FALSE(applied);
		CHECK(applied.GetError().Category() == Backend::ErrorCategory::InvalidData);
		if (std::isnan(bad.value)) CHECK(std::isnan(presenter.Draft().*bad.field)); else CHECK(presenter.Draft().*bad.field == bad.value);
		const auto canceled = presenter.Cancel(); CHECK(canceled.settings.initial_yaw == 90); CHECK(canceled.settings.initial_pitch == 60); CHECK(canceled.settings.initial_fov == 50); CHECK(canceled.return_focus == 204);
	}
}
TEST_CASE("W36-007 settings intents leave every tile field native RNG dates and company account unchanged")
{
	Snapshot::StopTickSnapshotSource(); Map::Allocate(64, 64);
	for (auto tile : Map::Iterate()) { if (IsInnerTile(tile)) MakeClear(tile, ClearGround::Grass, 3); else MakeVoid(tile); SetTileHeight(tile, 4); }
	AutoRestoreBackup seed(_settings_game.game_creation.generation_seed, uint32_t(202512));
	AutoRestoreBackup climate(_settings_game.game_creation.landscape, LandscapeType::Tropic);
	REQUIRE(Company::CanAllocateItem()); std::unique_ptr<Company> account(Company::Create()); account->money = 837129; account->current_loan = 12300;
	const auto before = NativeFixtureHash(); const auto *options = FindWindowById(WindowClass::GameOptions, to_underlying(GameOptionsWindowNumber::GameOptions));
	for (uint8_t scale : {1, 2}) {
		SettingsPresenter presenter({}, 204); presenter.Draft().ui_scale = scale; presenter.Draft().reduced_motion = true;
		presenter.Draft().initial_yaw = 135; presenter.Draft().initial_pitch = 20; presenter.Draft().initial_fov = 80;
		const auto applied = presenter.Apply(); REQUIRE(applied); CHECK(applied.Value().settings.ui_scale == scale);
		CHECK(NativeFixtureHash() == before); presenter.Cancel(); CHECK(NativeFixtureHash() == before);
		CHECK(FindWindowById(WindowClass::GameOptions, to_underlying(GameOptionsWindowNumber::GameOptions)) == options);
	}
	// Prove the fingerprint sees native state, rather than merely hashing the new UI settings.
	auto tile = Tile(TileXY(8, 8)); tile.m8() ^= 1; CHECK(NativeFixtureHash() != before); tile.m8() ^= 1;
	_random.state[0] ^= 1; CHECK(NativeFixtureHash() != before); _random.state[0] ^= 1;
	_settings_game.game_creation.generation_seed ^= 1; CHECK(NativeFixtureHash() != before); _settings_game.game_creation.generation_seed ^= 1;
	account->money += 1; CHECK(NativeFixtureHash() != before); account->money -= 1; CHECK(NativeFixtureHash() == before);
}
