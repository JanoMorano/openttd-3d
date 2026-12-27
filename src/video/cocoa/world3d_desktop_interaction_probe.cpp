/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_desktop_interaction_probe.cpp The scripted desktop interaction run (W05-020). */

#include "../../stdafx.h"

#include "world3d_desktop_interaction_probe.h"

#include "../../company_base.h"
#include "../../company_func.h"
#include "../../company_gui.h"
#include "../../core/format.hpp"
#include "../../core/backup_type.hpp"
#include "../../gfx_func.h"
#include "../../gfx_type.h"
#include "../../gui.h"
#include "../../tilehighlight_func.h"
#include "../../tile_map.h"
#include "../../command_func.h"
#include "../../command_type.h"
#include "../../misc_cmd.h"
#include "../../openttd.h"
#include "../../querystring_gui.h"
#include "../../textbuf_gui.h"
#include "../../strings_func.h"
#include "../../screenshot.h"
#include "../../fileio_func.h"
#include "../../window_func.h"
#include "../../window_gui.h"
#include "../../world3d/world3d.h"

#include "../../widgets/company_widget.h"
#include "../../table/strings.h"
#include "../../table/sprites.h"

#include <cstdio>
#include <filesystem>
#include <iterator>
#include <cstdlib>
#include <string>
#include <unistd.h>
#include <vector>

#include "../../safeguards.h"

namespace {

/** The name the script types; the W is what proves the camera keeps its hands off. */
constexpr std::string_view TYPED_NAME = "W05 Wagon Works";

/** How many frames one step may wait for the game to catch up. */
constexpr uint32_t STEP_TIMEOUT_FRAMES = 600;

/** Where the script is. */
enum class Step : uint8_t {
	AwaitGame,
	Unpause,
	EnterWorld3D,
	AwaitWorld3D,
	OpenFinances,
	AwaitFinances,
	DragFinances,
	AwaitDrag,
	OpenCompany,
	AwaitCompany,
	ClickCompanyName,
	AwaitQuery,
	ClearName,
	TypeName,
	CheckTyped,
	ConfirmName,
	AwaitName,
	CloseWindows,
	AwaitClosed,
	WheelReview,
	CameraKeySurvey,
	DragOverGui,
	DragOverModal,
	DragOverWorld,
	Screenshot,
	Finish,
};

constexpr std::string_view StepName(Step step)
{
	switch (step) {
		case Step::AwaitGame: return "await-game";
		case Step::Unpause: return "unpause";
		case Step::EnterWorld3D: return "enter-3d";
		case Step::AwaitWorld3D: return "await-3d";
		case Step::OpenFinances: return "open-finances";
		case Step::AwaitFinances: return "await-finances";
		case Step::DragFinances: return "drag-finances";
		case Step::AwaitDrag: return "await-drag";
		case Step::OpenCompany: return "open-company";
		case Step::AwaitCompany: return "await-company";
		case Step::ClickCompanyName: return "click-company-name";
		case Step::AwaitQuery: return "await-query";
		case Step::ClearName: return "clear-name";
		case Step::TypeName: return "type-name";
		case Step::CheckTyped: return "check-typed";
		case Step::ConfirmName: return "confirm-name";
		case Step::AwaitName: return "await-name";
		case Step::CloseWindows: return "close-windows";
		case Step::AwaitClosed: return "await-closed";
		case Step::WheelReview: return "wheel-review";
		case Step::CameraKeySurvey: return "camera-key-survey";
		case Step::DragOverGui: return "drag-over-gui";
		case Step::DragOverModal: return "drag-over-modal";
		case Step::DragOverWorld: return "drag-over-world";
		case Step::Screenshot: return "screenshot";
		case Step::Finish: return "finish";
	}
	return "finish";
}

/** One recorded observation, written into the record. */
struct Observation {
	std::string name;
	bool pass = false;
	std::string detail;
};

struct Probe {
	Step step = Step::AwaitGame;
	uint32_t frames_in_step = 0;
	uint32_t frames = 0;
	std::vector<Observation> observations;
	std::string failure;

	/* What the script measured along the way. */
	int finances_left = 0;
	int finances_top = 0;
	int drag_target_x = 0;
	int drag_target_y = 0;
	float camera_before_x = 0.0f, camera_before_y = 0.0f, camera_before_z = 0.0f;
	float camera_typing_x = 0.0f, camera_typing_y = 0.0f, camera_typing_z = 0.0f;
	size_t typed = 0;
	size_t camera_key = 0;
	std::string camera_keys_that_moved;
	std::string camera_keys_consumed;
	float look_yaw = 0.0f;
	float look_pitch = 0.0f;
	std::string screenshot_name;
};

Probe &GetProbe()
{
	static Probe probe;
	return probe;
}

void Record(std::string_view name, bool pass, std::string detail)
{
	GetProbe().observations.push_back(Observation{std::string(name), pass, std::move(detail)});
	if (!pass && GetProbe().failure.empty()) GetProbe().failure = fmt::format("{}: {}", name, GetProbe().observations.back().detail);
}

void Advance(Step next)
{
	GetProbe().step = next;
	GetProbe().frames_in_step = 0;
}

/** Puts the pointer at @p x, @p y and clicks once through the ordinary path. */
void ClickAt(int x, int y)
{
	_cursor.UpdateCursorPosition(x, y);
	_left_button_down = true;
	_left_button_clicked = false;
	HandleMouseEvents();
	_left_button_down = false;
	_left_button_clicked = false;
	HandleMouseEvents();
}

/** Presses @p keycode, optionally typing @p character, through the ordinary path. */
void PressKey(uint16_t keycode, char32_t character)
{
	HandleKeypress(keycode, character);
}

/** The centre of @p widget of @p w, in screen coordinates. */
bool WidgetCentre(const Window *w, WidgetID widget, int &x, int &y)
{
	if (w == nullptr) return false;
	const NWidgetBase *part = w->GetWidget<NWidgetBase>(widget);
	if (part == nullptr || part->current_x == 0 || part->current_y == 0) return false;
	x = w->left + part->pos_x + part->current_x / 2;
	y = w->top + part->pos_y + part->current_y / 2;
	return true;
}

/** Whether a text entry currently has the keyboard. */
bool TextEntryIsFocused()
{
	const Window *w = _focused_window;
	return w != nullptr && w->nested_focus != nullptr && w->nested_focus->type == WWT_EDITBOX;
}

/** The text the focused edit box currently holds. */
std::string FocusedEditBoxText()
{
	const Window *w = _focused_window;
	if (w == nullptr || w->nested_focus == nullptr) return {};
	const QueryString *query = w->GetQueryString(w->nested_focus->GetIndex());
	if (query == nullptr) return {};
	return std::string(query->text.GetText());
}

void WriteRecordAndExit()
{
	Probe &probe = GetProbe();
	const char *output = std::getenv("OUTPUT");
	const bool passed = probe.failure.empty();

	std::string body = "{\n  \"schema_version\": 1,\n  \"task\": \"W05-020\",\n";
	body += fmt::format("  \"result\": \"{}\",\n", passed ? "pass" : "fail");
	body += fmt::format("  \"frames\": {},\n", probe.frames);
	body += fmt::format("  \"typed_name\": \"{}\",\n", TYPED_NAME);
	if (!passed) body += fmt::format("  \"failure\": \"{}\",\n", probe.failure);
	body += fmt::format("  \"screenshot\": \"{}\",\n", probe.screenshot_name);
	body += "  \"observations\": [\n";
	for (size_t index = 0; index < probe.observations.size(); ++index) {
		const Observation &observation = probe.observations[index];
		body += fmt::format("    {{ \"name\": \"{}\", \"result\": \"{}\", \"detail\": \"{}\" }}{}\n",
			observation.name, observation.pass ? "pass" : "fail", observation.detail,
			index + 1 == probe.observations.size() ? "" : ",");
	}
	body += "  ]\n}\n";

	if (output != nullptr) {
		const std::string path = fmt::format("{}/result.json", output);
		if (FILE *file = std::fopen(path.c_str(), "wb"); file != nullptr) {
			std::fwrite(body.data(), 1, body.size(), file);
			std::fclose(file);
		}
	}
	std::fwrite(body.data(), 1, body.size(), stdout);
	/* The driver is mid-frame; unwinding through it would tear down AppKit from
	 * the wrong place, as W04-010 found. Flush and leave. */
	std::fflush(nullptr);
	_exit(passed ? 0 : 1);
}

}

bool World3DStrategyProbeAdmission(std::string_view mode, std::string_view output)
{
	const std::filesystem::path path(output);
	return mode == "strategy-v1" && !output.empty() && path.is_absolute() && !path.filename().empty();
}

std::optional<double> World3DStrategyProbeElapsed(double started, double now)
{
	if (!std::isfinite(started) || !std::isfinite(now) || now < started || !std::isfinite(now - started)) return std::nullopt;
	return now - started;
}

bool World3DStrategyCopyBgra(std::span<const uint8_t> rgba, uint32_t source_width, uint32_t source_height,
	std::span<uint8_t> bgra, uint32_t width, uint32_t height, size_t pitch_bytes)
{
	if (source_width == 0 || source_height == 0 || width == 0 || height == 0 ||
		rgba.size() / 4 / source_width < source_height || pitch_bytes / 4 < width ||
		bgra.size() / pitch_bytes < height) return false;
	const bool fit_width = uint64_t(width) * source_height <= uint64_t(height) * source_width;
	const uint32_t fitted_width = fit_width ? width : std::max<uint32_t>(1, uint64_t(height) * source_width / source_height);
	const uint32_t fitted_height = fit_width ? std::max<uint32_t>(1, uint64_t(width) * source_height / source_width) : height;
	const uint32_t left = (width - fitted_width) / 2, top = (height - fitted_height) / 2;
	for (uint32_t y = 0; y < height; ++y) {
		for (uint32_t x = 0; x < width; ++x) {
			uint8_t *pixel = bgra.data() + y * pitch_bytes + size_t(x) * 4;
			pixel[0] = pixel[1] = pixel[2] = 0;
			pixel[3] = 255;
			if (x < left || x >= left + fitted_width || y < top || y >= top + fitted_height) continue;
			const size_t sx = uint64_t(x - left) * source_width / fitted_width, sy = uint64_t(y - top) * source_height / fitted_height;
			const uint8_t *source = rgba.data() + (sy * source_width + sx) * 4;
			pixel[0] = source[2]; pixel[1] = source[1]; pixel[2] = source[0]; pixel[3] = source[3];
		}
	}
	return true;
}

bool IsWorld3DStrategyProbeEnabled()
{
	const char *mode = std::getenv("OPENTTD_W05_020"), *output = std::getenv("OUTPUT");
	return mode != nullptr && output != nullptr && World3DStrategyProbeAdmission(mode, output);
}

static std::vector<World3DStrategyNativeEvent> _strategy_native_events;

void ObserveWorld3DStrategyNativeEvent(std::string_view action, bool accepted, int x, int y, int value)
{
	if (!IsWorld3DStrategyProbeEnabled()) return;
	const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
	_strategy_native_events.push_back({now, std::string(action), accepted, x, y, value});
}

std::vector<World3DStrategyNativeEvent> TakeWorld3DStrategyNativeEvents()
{
	std::vector<World3DStrategyNativeEvent> events;
	events.swap(_strategy_native_events);
	return events;
}

bool IsWorld3DDesktopInteractionProbeEnabled()
{
	const char *mode = std::getenv("OPENTTD_W05_020");
	return mode != nullptr && (std::string_view(mode) == "desktop-v1" || std::string_view(mode) == "pointer-review-v1") && std::getenv("OUTPUT") != nullptr;
}

void TickWorld3DDesktopInteractionProbe()
{
	/* The video driver's input phase owns the game-state lock. Do not change
	 * company context outside that lock, racing the simulation's OWNER_NONE. */
	assert(IsLocalCompany());
	Probe &probe = GetProbe();
	const bool pointer_review = std::string_view(std::getenv("OPENTTD_W05_020")) == "pointer-review-v1";
	++probe.frames;
	++probe.frames_in_step;

	if (probe.frames_in_step > STEP_TIMEOUT_FRAMES) {
		Record(StepName(probe.step), false, fmt::format("step did not complete within {} frames", STEP_TIMEOUT_FRAMES));
		WriteRecordAndExit();
	}

	const CompanyID company = _local_company;

	switch (probe.step) {
		case Step::AwaitGame: {
			const Window *main = GetMainWindow();
			if (_game_mode != GameMode::Normal || main == nullptr || main->viewport == nullptr || !Company::IsValidID(company)) return;
			Record("game-is-running", true, fmt::format("a normal game with a main viewport and a local company; pause mode {}", _pause_mode.base()));
			Advance(Step::Unpause);
			return;
		}

		case Step::Unpause: {
			/* A paused game refuses the commands the GUI posts, so the script
			 * would type a name that never reaches the company. Unpause through
			 * the same command the toolbar's button posts. */
			if (_pause_mode.Any()) {
				if (probe.frames_in_step == 1) Command<Commands::Pause>::Post(PauseMode::Normal, false);
				return;
			}
			Record("game-is-unpaused", true, "the simulation is running, so commands the GUI posts take effect");
			Advance(Step::EnterWorld3D);
			return;
		}

		case Step::EnterWorld3D: {
			if (pointer_review) {
				/* MainWindow callbacks are no-ops: exercise real placement state
				 * without allowing this regression to post a construction command. */
				SetObjectToPlaceWnd(SPR_CURSOR_MOUSE, PAL_NONE, HT_RECT, GetMainWindow());
				VpStartPlaceSizing(TileXY(8, 8), VPM_X_AND_Y, DDSP_DEMOLISH_AREA);
				_left_button_down = true;
			}
			/* Ctrl+F3 through the ordinary keyboard path, exactly as a player. */
			PressKey(WKC_CTRL | WKC_F3, 0);
			Advance(Step::AwaitWorld3D);
			return;
		}

		case Step::AwaitWorld3D: {
			if (!World3D::IsActive()) return;
			if (pointer_review) {
				const Window *main = GetMainWindow();
				_cursor.UpdateCursorPosition(main->width / 4, main->height * 3 / 4);
				_left_button_down = false;
				HandleMouseEvents();
				Record("classic-sizing-cancelled-before-world-mouse-up", _special_mouse_mode == SpecialMouseMode::None && _thd.place_mode == HT_NONE, "mode transition must abort classic placement, not finalize invisible-world sizing");
				ResetObjectToPlace();
				SetObjectToPlaceWnd(SPR_CURSOR_MOUSE, PAL_NONE, HT_SPECIAL, GetMainWindow());
				HandleMouseEvents();
				Record("classic-presize-cancelled-in-world3d", _special_mouse_mode == SpecialMouseMode::None && _thd.place_mode == HT_NONE, "classic world preview must not remain armed");
				ResetObjectToPlace();
			}
			World3D::CameraPosition(probe.camera_before_x, probe.camera_before_y, probe.camera_before_z);
			Record("entered-3d", true, fmt::format("World3D active after {} frames", probe.frames_in_step));
			Advance(Step::OpenFinances);
			return;
		}

		case Step::OpenFinances: {
			ShowCompanyFinances(company);
			Advance(Step::AwaitFinances);
			return;
		}

		case Step::AwaitFinances: {
			Window *w = FindWindowById(WindowClass::Finances, company.base());
			if (w == nullptr) return;
			probe.finances_left = w->left;
			probe.finances_top = w->top;
			Record("finances-window-open", true, fmt::format("at {},{} in the authoritative window list", w->left, w->top));
			Advance(Step::DragFinances);
			return;
		}

		case Step::DragFinances: {
			Window *w = FindWindowById(WindowClass::Finances, company.base());
			if (w == nullptr) {
				Record("drag-finances", false, "the finances window disappeared before the drag");
				WriteRecordAndExit();
			}
			int caption_x = 0;
			int caption_y = 0;
			if (!WidgetCentre(w, WID_CF_CAPTION, caption_x, caption_y)) {
				Record("drag-finances", false, "the finances window has no caption to drag");
				WriteRecordAndExit();
			}
			/* Press on the caption, move, release: the real dispatcher decides
			 * that this is a window drag. */
			probe.drag_target_x = w->left + 60;
			probe.drag_target_y = w->top + 40;
			_cursor.UpdateCursorPosition(caption_x, caption_y);
			_left_button_down = true;
			_left_button_clicked = false;
			HandleMouseEvents();
			_cursor.UpdateCursorPosition(caption_x + 60, caption_y + 40);
			HandleMouseEvents();
			_left_button_down = false;
			HandleMouseEvents();
			Advance(Step::AwaitDrag);
			return;
		}

		case Step::AwaitDrag: {
			const Window *w = FindWindowById(WindowClass::Finances, company.base());
			if (w == nullptr) return;
			if (w->left == probe.finances_left && w->top == probe.finances_top) return;
			Record("window-drag-moved-the-authoritative-window", true,
				fmt::format("from {},{} to {},{}", probe.finances_left, probe.finances_top, w->left, w->top));
			Advance(Step::OpenCompany);
			return;
		}

		case Step::OpenCompany: {
			ShowCompany(company);
			Advance(Step::AwaitCompany);
			return;
		}

		case Step::AwaitCompany: {
			const Window *w = FindWindowById(WindowClass::Company, company.base());
			if (w == nullptr) return;
			Record("company-window-open", true, "the window that owns the rename button is up");
			Advance(Step::ClickCompanyName);
			return;
		}

		case Step::ClickCompanyName: {
			const Window *w = FindWindowById(WindowClass::Company, company.base());
			int x = 0;
			int y = 0;
			if (w == nullptr || !WidgetCentre(w, WID_C_COMPANY_NAME, x, y)) {
				Record("click-company-name", false, "the company name button is not on screen");
				WriteRecordAndExit();
			}
			ClickAt(x, y);
			Advance(Step::AwaitQuery);
			return;
		}

		case Step::AwaitQuery: {
			if (!TextEntryIsFocused()) return;
			World3D::CameraPosition(probe.camera_typing_x, probe.camera_typing_y, probe.camera_typing_z);
			Record("text-entry-focused", true, fmt::format("clicking the name button opened an edit box holding '{}'", FocusedEditBoxText()));
			Advance(Step::ClearName);
			return;
		}

		case Step::ClearName: {
			/* The box opens holding the current name with the caret at its end,
			 * so a player clears it before typing. One key per frame, as a
			 * player's hands would. */
			if (!FocusedEditBoxText().empty()) {
				PressKey(WKC_BACKSPACE, 0);
				probe.frames_in_step = 0;
				return;
			}
			Record("edit-box-cleared", true, "backspace emptied the box through the ordinary key path");
			Advance(Step::TypeName);
			return;
		}

		case Step::TypeName: {
			/* One character per frame, so each keystroke is a separate event
			 * the routing has to decide about. */
			if (probe.typed < TYPED_NAME.size()) {
				const char character = TYPED_NAME[probe.typed];
				PressKey(0, static_cast<char32_t>(character));
				++probe.typed;
				probe.frames_in_step = 0;
				return;
			}
			/* Every character is in, including the W and the two more W's: if
			 * any of them had reached the camera it would have moved. */
			float x = 0.0f;
			float y = 0.0f;
			float z = 0.0f;
			World3D::CameraPosition(x, y, z);
			const bool still = x == probe.camera_typing_x && y == probe.camera_typing_y && z == probe.camera_typing_z;
			Record("camera-did-not-move-while-typing", still,
				still ? fmt::format("{} characters typed, camera unchanged at {:.3f},{:.3f},{:.3f}", TYPED_NAME.size(), x, y, z)
					: fmt::format("camera moved to {:.3f},{:.3f},{:.3f} while an edit box had focus", x, y, z));
			if (!still) WriteRecordAndExit();
			Advance(Step::CheckTyped);
			return;
		}

		case Step::CheckTyped: {
			const std::string text = FocusedEditBoxText();
			const bool matches = text == TYPED_NAME;
			Record("typed-text-reached-the-edit-box", matches,
				matches ? fmt::format("the edit box holds '{}'", text) : fmt::format("the edit box holds '{}', not '{}'", text, TYPED_NAME));
			if (!matches) WriteRecordAndExit();
			Advance(Step::ConfirmName);
			return;
		}

		case Step::ConfirmName: {
			PressKey(WKC_RETURN, 0);
			Advance(Step::AwaitName);
			return;
		}

		case Step::AwaitName: {
			const Company *c = Company::GetIfValid(company);
			if (c == nullptr || c->name != TYPED_NAME) {
				if (probe.frames_in_step < 300) return;
				Record("company-name-changed-in-the-authoritative-state", false,
					fmt::format("after {} frames Company::name is '{}', the query window is {}",
						probe.frames_in_step, c == nullptr ? "<no company>" : c->name,
						FindWindowById(WindowClass::QueryString, 0) == nullptr ? "closed" : "still open"));
				WriteRecordAndExit();
			}
			Record("company-name-changed-in-the-authoritative-state", true,
				fmt::format("Company::name is now '{}'", c->name));
			Advance(Step::CloseWindows);
			return;
		}

		case Step::CloseWindows: {
			CloseWindowById(WindowClass::Company, company.base());
			CloseWindowById(WindowClass::Finances, company.base());
			Advance(Step::AwaitClosed);
			return;
		}

		case Step::AwaitClosed: {
			if (FindWindowById(WindowClass::Company, company.base()) != nullptr) return;
			if (FindWindowById(WindowClass::Finances, company.base()) != nullptr) return;
			if (TextEntryIsFocused()) return;
			Record("gui-windows-closed", true, "neither window is in the window list any more");
			World3D::CameraPosition(probe.camera_before_x, probe.camera_before_y, probe.camera_before_z);
			Advance(pointer_review ? Step::WheelReview : Step::CameraKeySurvey);
			return;
		}

		case Step::WheelReview: {
			AutoRestoreBackup scroll_mode(_settings_client.gui.scrollwheel_scrolling, ScrollWheelScrolling::ScrollMap);
			const Window *main = GetMainWindow();
			_cursor.UpdateCursorPosition(main->width / 4, main->height * 3 / 4);
			_cursor.h_wheel = 16.0f;
			_cursor.v_wheel = 16.0f;
			_cursor.wheel_moved = true;
			HandleMouseEvents();
			Record("main-world-wheel-does-not-remain-pending", !_cursor.wheel_moved && _cursor.h_wheel == 0 && _cursor.v_wheel == 0, "discard unsupported world scroll without leaking it into classic GUI");
			ShowExtraViewportWindow(TileXY(8, 8));
			Window *extra = FindWindowById(WindowClass::ExtraViewport, 0);
			if (extra == nullptr || extra->viewport == nullptr) {
				Record("secondary-viewport", false, "extra viewport was not created");
				WriteRecordAndExit();
			}
			const auto before_x = extra->viewport->dest_scrollpos_x;
			const auto before_y = extra->viewport->dest_scrollpos_y;
			_cursor.UpdateCursorPosition(extra->viewport->left + extra->viewport->width / 2, extra->viewport->top + extra->viewport->height / 2);
			SetObjectToPlaceWnd(SPR_CURSOR_MOUSE, PAL_NONE, HT_SPECIAL, GetMainWindow());
			HandleMouseEvents();
			Record("secondary-viewport-retains-classic-presize", _special_mouse_mode == SpecialMouseMode::Presize && _thd.place_mode == HT_SPECIAL, "the primary-world guard must not disable classic GUI viewport placement");
			ResetObjectToPlace();
			HandleMouseEvents();
			HandleMouseEvents();
			Record("secondary-viewport-rejects-stale-main-world-wheel", extra->viewport->dest_scrollpos_x == before_x && extra->viewport->dest_scrollpos_y == before_y, "pointer transition alone must not scroll the classic viewport");
			_cursor.h_wheel = 16.0f;
			_cursor.v_wheel = 16.0f;
			_cursor.wheel_moved = true;
			HandleMouseEvents();
			HandleMouseEvents();
			Record("secondary-viewport-retains-its-own-wheel-input", extra->viewport->dest_scrollpos_x != before_x || extra->viewport->dest_scrollpos_y != before_y, "fresh secondary GUI wheel still reaches classic scrolling");
			_scrolling_viewport = false;
			_cursor.fix_at = false;
			_cursor.h_wheel = _cursor.v_wheel = 0;
			_cursor.wheel_moved = false;
			CloseWindowByClass(WindowClass::ExtraViewport);
			Advance(Step::CameraKeySurvey);
			return;
		}

		case Step::CameraKeySurvey: {
			/* Sweep the camera's own keys one per frame through the ordinary
			 * keyboard path, measuring which ones actually reach it. The game
			 * already binds some of these: 'W' is its global hotkey for raising
			 * land, and by W05-014's order the game's binding wins. Measuring
			 * the set is better than assuming one. */
			static constexpr std::string_view CAMERA_KEYS = "ASDQE";
			if (probe.camera_key >= CAMERA_KEYS.size()) {
				/* Recorded as what it is: a measurement of which camera keys
				 * OpenTTD's own global hotkeys already own. It is not this
				 * task's failure — W05-014 says the game's binding wins — but
				 * it is what W06-010 has to resolve before WASD is a camera
				 * control at all. */
				Record("camera-keys-owned-by-the-game", true,
					fmt::format("with no game window open, keys reaching the camera: {}; keys the game took first: {}",
						probe.camera_keys_that_moved.empty() ? "none" : probe.camera_keys_that_moved,
						probe.camera_keys_consumed.empty() ? "none" : probe.camera_keys_consumed));
				Advance(Step::DragOverGui);
				return;
			}

			float before_x = 0.0f;
			float before_y = 0.0f;
			float before_z = 0.0f;
			World3D::CameraPosition(before_x, before_y, before_z);
			const char key = CAMERA_KEYS[probe.camera_key];
			PressKey(static_cast<uint16_t>(key), static_cast<char32_t>(key));
			float after_x = 0.0f;
			float after_y = 0.0f;
			float after_z = 0.0f;
			World3D::CameraPosition(after_x, after_y, after_z);
			std::string &bucket = (after_x != before_x || after_y != before_y || after_z != before_z) ? probe.camera_keys_that_moved : probe.camera_keys_consumed;
			if (!bucket.empty()) bucket += ",";
			bucket += key;
			++probe.camera_key;
			probe.frames_in_step = 0;
			return;
		}

		case Step::DragOverGui: {
			/* The GUI is closed by now, so re-open one over the viewport and
			 * drag inside it: the pointer belongs to the window, and the camera
			 * must not turn. This is W05-012's rule measured on the real
			 * dispatcher. */
			if (probe.frames_in_step == 1) {
				ShowCompanyFinances(company);
				return;
			}
			const Window *w = FindWindowById(WindowClass::Finances, company.base());
			if (w == nullptr) return;

			World3D::CameraOrientation(probe.look_yaw, probe.look_pitch);
			const int inside_x = w->left + w->width / 2;
			const int inside_y = w->top + w->height / 2;
			_cursor.UpdateCursorPosition(inside_x, inside_y);
			_left_button_down = true;
			_left_button_clicked = false;
			HandleMouseEvents();
			_cursor.UpdateCursorPosition(inside_x + 40, inside_y + 25);
			HandleMouseEvents();
			_left_button_down = false;
			HandleMouseEvents();

			float yaw = 0.0f;
			float pitch = 0.0f;
			World3D::CameraOrientation(yaw, pitch);
			const bool still = yaw == probe.look_yaw && pitch == probe.look_pitch;
			Record("camera-did-not-turn-while-the-pointer-was-on-a-window", still,
				still ? fmt::format("a drag inside the finances window left the camera at yaw {:.4f} pitch {:.4f}", yaw, pitch)
					: fmt::format("the camera turned to yaw {:.4f} pitch {:.4f} while the pointer was on a window", yaw, pitch));
			if (!still) WriteRecordAndExit();

			CloseWindowById(WindowClass::Finances, company.base());
			Advance(Step::DragOverModal);
			return;
		}

		case Step::DragOverModal: {
			if (probe.frames_in_step == 1) {
				ShowQuery(GetEncodedString(STR_JUST_RAW_STRING, std::string("W05 modal")),
					GetEncodedString(STR_JUST_RAW_STRING, std::string("World input must be blocked")), nullptr, nullptr);
				return;
			}
			if (FindWindowById(WindowClass::ConfirmPopupQuery, 0) == nullptr) return;
			World3D::CameraOrientation(probe.look_yaw, probe.look_pitch);
			const Window *main = GetMainWindow();
			_cursor.UpdateCursorPosition(main->width / 4, main->height * 3 / 4);
			_left_button_down = true;
			_left_button_clicked = false;
			HandleMouseEvents();
			_cursor.UpdateCursorPosition(main->width / 4 + 30, main->height * 3 / 4 + 20);
			HandleMouseEvents();
			float yaw, pitch;
			World3D::CameraOrientation(yaw, pitch);
			const bool blocked = !World3D::IsMouseCaptured() && yaw == probe.look_yaw && pitch == probe.look_pitch;
			_left_button_down = false;
			HandleMouseEvents();
			Record("modal-blocks-world-drag-outside-its-bounds", blocked, "real dispatcher, zero camera movement and no capture");
			if (!blocked) WriteRecordAndExit();
			CloseWindowByClass(WindowClass::ConfirmPopupQuery);
			Advance(Step::DragOverWorld);
			return;
		}

		case Step::DragOverWorld: {
			if (FindWindowById(WindowClass::Finances, company.base()) != nullptr) return;

			/* The same gesture, now on the world itself. */
			const Window *main = GetMainWindow();
			if (main == nullptr) return;
			World3D::CameraOrientation(probe.look_yaw, probe.look_pitch);
			const int world_x = main->width / 2;
			const int world_y = main->height / 2;
			const uint32_t mouse_mode_before = static_cast<uint32_t>(_special_mouse_mode);
			const bool scrolling_before = _scrolling_viewport;
			_cursor.UpdateCursorPosition(world_x - 20, world_y - 10);
			_left_button_down = true;
			_left_button_clicked = false;
			HandleMouseEvents();
			const bool captured_after_press = World3D::IsMouseCaptured();
			for (int move = 1; move <= 4; ++move) {
				_cursor.UpdateCursorPosition(world_x + move * 12, world_y + move * 6);
				HandleMouseEvents();
			}
			const bool captured_after_motion = World3D::IsMouseCaptured();
			_left_button_down = false;
			HandleMouseEvents();
			Record("viewport-drag-released-the-pointer", !World3D::IsMouseCaptured(), "ordinary button release before any modal ends camera capture");
			/* A separate second drag tests modal cancellation, not mouse-up. */
			_left_button_down = true;
			_left_button_clicked = false;
			HandleMouseEvents();
			_cursor.UpdateCursorPosition(world_x + 60, world_y + 30);
			HandleMouseEvents();
			Record("second-camera-drag-captured-before-modal", World3D::IsMouseCaptured(), "independent real-dispatcher capture for modal cancellation");
			float before_modal_yaw, before_modal_pitch;
			World3D::CameraOrientation(before_modal_yaw, before_modal_pitch);
			ShowQuery(GetEncodedString(STR_JUST_RAW_STRING, std::string("W05 modal during drag")),
				GetEncodedString(STR_JUST_RAW_STRING, std::string("Cancel existing camera capture")), nullptr, nullptr);
			_cursor.UpdateCursorPosition(world_x + 80, world_y + 40);
			HandleMouseEvents();
			float modal_yaw, modal_pitch;
			World3D::CameraOrientation(modal_yaw, modal_pitch);
			const bool modal_cancelled = !World3D::IsMouseCaptured() && modal_yaw == before_modal_yaw && modal_pitch == before_modal_pitch;
			Record("modal-cancels-existing-camera-drag", modal_cancelled, "new modal must release capture and reject subsequent motion");
			_left_button_down = false;
			HandleMouseEvents();
			CloseWindowByClass(WindowClass::ConfirmPopupQuery);
			Record("viewport-drag-took-the-pointer", captured_after_motion,
				fmt::format("through the dispatcher — captured after the press: {}, after the motion: {}, special mouse mode {} scrolling {} before the press",
					captured_after_press ? "yes" : "no", captured_after_motion ? "yes" : "no",
					mouse_mode_before, scrolling_before ? "yes" : "no"));

			float yaw = 0.0f;
			float pitch = 0.0f;
			World3D::CameraOrientation(yaw, pitch);
			const bool turned = yaw != probe.look_yaw || pitch != probe.look_pitch;
			Record("camera-turned-once-the-gui-was-out-of-the-way", turned,
				turned ? fmt::format("from yaw {:.4f} pitch {:.4f} to yaw {:.4f} pitch {:.4f}", probe.look_yaw, probe.look_pitch, yaw, pitch)
					: fmt::format("a drag on the world left the camera at yaw {:.4f} pitch {:.4f}", yaw, pitch));
			if (!turned) WriteRecordAndExit();
			Advance(Step::Screenshot);
			return;
		}

		case Step::Screenshot: {
			if (pointer_review) {
				Record("input-review-complete", true, "input-only regression; no screenshot requested or read back");
				WriteRecordAndExit();
			}
			probe.screenshot_name = "w05_020_desktop";
			const bool made = MakeScreenshot(SC_VIEWPORT, probe.screenshot_name);
			Record("screenshot-queued", made, made ? "the viewport capture was scheduled; file verification follows" : "MakeScreenshot refused");
			if (!made) WriteRecordAndExit();
			Advance(Step::Finish);
			return;
		}

		case Step::Finish: {
			/* Tick may return without a draw tick. Observe the queued writer's
			 * actual file, not an arbitrary number of outer-loop iterations. */
			if (_full_screenshot_path.empty() || !FileExists(_full_screenshot_path)) return;
			Record("screenshot-file-written", true, _full_screenshot_path);
			Record("script-complete", true, fmt::format("{} frames in all", probe.frames));
			WriteRecordAndExit();
			return;
		}
	}
}
