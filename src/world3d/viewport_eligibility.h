/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file viewport_eligibility.h Which viewport becomes 3D, and which stay classic (W05-002). */

#ifndef WORLD3D_VIEWPORT_ELIGIBILITY_H
#define WORLD3D_VIEWPORT_ELIGIBILITY_H

#include <cstdint>
#include <string_view>

namespace World3D {

/**
 * Every kind of viewport or window surface the GUI inventory lists. One of
 * them becomes 3D in the first cycle; the rest keep drawing classic pixels.
 */
enum class ViewportKind : uint8_t {
	MainWorld, ///< The principal game viewport of the main window.
	SecondaryViewport, ///< An extra viewport window the player opened.
	SmallMap, ///< The small map or minimap.
	ToolbarOrWindow, ///< Toolbars, management windows, query windows.
	DropdownOrModal, ///< Dropdowns, menus, modal dialogues.
	TooltipOrGlyph, ///< Tooltips and glyph overlays.
	IntroOrMenu, ///< The intro screen and the main menu.
	ScenarioEditor, ///< The scenario editor's own viewport.
	LoadingScreen, ///< The loading and generation screens.
	Cursor, ///< The cursor, software or system.
};

/** Stable identifier of a kind, for logs and diagnostics. */
constexpr std::string_view ViewportKindName(ViewportKind kind)
{
	switch (kind) {
		case ViewportKind::MainWorld: return "main-world";
		case ViewportKind::SecondaryViewport: return "secondary-viewport";
		case ViewportKind::SmallMap: return "small-map";
		case ViewportKind::ToolbarOrWindow: return "toolbar-or-window";
		case ViewportKind::DropdownOrModal: return "dropdown-or-modal";
		case ViewportKind::TooltipOrGlyph: return "tooltip-or-glyph";
		case ViewportKind::IntroOrMenu: return "intro-or-menu";
		case ViewportKind::ScenarioEditor: return "scenario-editor";
		case ViewportKind::LoadingScreen: return "loading-screen";
		case ViewportKind::Cursor: return "cursor";
	}
	return "toolbar-or-window";
}

/** How a surface is drawn this frame. */
enum class ViewportPresentation : uint8_t {
	Classic, ///< Classic pixels, drawn by OpenTTD into the software surface.
	World3D, ///< A transparent hole in the overlay, with the 3D world behind it.
};

/** Stable identifier of a presentation. */
constexpr std::string_view ViewportPresentationName(ViewportPresentation presentation)
{
	return presentation == ViewportPresentation::World3D ? "world3d" : "classic";
}

/**
 * What the predicate needs to know about one surface. Everything here is a
 * fact the window system already has; nothing is a renderer type.
 */
struct ViewportState {
	ViewportKind kind = ViewportKind::ToolbarOrWindow;
	bool is_principal_game_viewport = false; ///< The main window's own viewport, not a copy of it.
	bool renderer_active = false; ///< The 3D mode is on and a backend is live.
	bool normal_game = false; ///< A game is loaded and running, not the intro or a generation screen.
	bool shaded = false; ///< The owning window is rolled up.
	bool zero_area = false; ///< The surface has no pixels this frame.
};

/**
 * Whether @p state is drawn in 3D this frame.
 *
 * Exactly one surface can be: the principal game viewport of the main window,
 * while a game is running and the renderer is live. Everything else keeps its
 * classic pixels — not because it could not be converted later, but because
 * converting it is a separate decision with its own evidence, and a predicate
 * that says "probably" would leave the composition undefined.
 *
 * The three suppressing facts are the ones that make a 3D draw meaningless
 * rather than merely unsupported: no running game to show, a window rolled
 * up, or a surface with no pixels.
 */
constexpr ViewportPresentation PresentationFor(const ViewportState &state)
{
	if (state.kind != ViewportKind::MainWorld) return ViewportPresentation::Classic;
	if (!state.is_principal_game_viewport) return ViewportPresentation::Classic;
	if (!state.renderer_active || !state.normal_game) return ViewportPresentation::Classic;
	if (state.shaded || state.zero_area) return ViewportPresentation::Classic;
	return ViewportPresentation::World3D;
}

/** Whether @p state is the surface the 3D world draws behind. */
constexpr bool IsWorld3DViewport(const ViewportState &state)
{
	return PresentationFor(state) == ViewportPresentation::World3D;
}

/** Keep the Classic fallback unless a live GUI collection owns the eligible viewport. */
constexpr bool ShouldDrawClassicViewport(const ViewportState &state, bool collecting_native_gui)
{
	return !collecting_native_gui || !IsWorld3DViewport(state);
}

/** Whether a kind could ever be 3D, whatever the rest of the state says. */
constexpr bool KindCanEverBe3D(ViewportKind kind) { return kind == ViewportKind::MainWorld; }

}

#endif /* WORLD3D_VIEWPORT_ELIGIBILITY_H */
