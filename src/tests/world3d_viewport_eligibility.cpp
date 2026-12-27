/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_viewport_eligibility.cpp Tests for the 3D viewport predicate (W05-002). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/viewport_eligibility.h"

#include <array>
#include <set>
#include <string>

#include "../safeguards.h"

using World3D::IsWorld3DViewport;
using World3D::KindCanEverBe3D;
using World3D::PresentationFor;
using World3D::ViewportKind;
using World3D::ViewportKindName;
using World3D::ViewportPresentation;
using World3D::ViewportPresentationName;
using World3D::ViewportState;

namespace {

/** Every kind the GUI composition inventory lists. */
constexpr std::array<ViewportKind, 10> ALL_KINDS = {
	ViewportKind::MainWorld, ViewportKind::SecondaryViewport, ViewportKind::SmallMap,
	ViewportKind::ToolbarOrWindow, ViewportKind::DropdownOrModal, ViewportKind::TooltipOrGlyph,
	ViewportKind::IntroOrMenu, ViewportKind::ScenarioEditor, ViewportKind::LoadingScreen,
	ViewportKind::Cursor,
};

/** The state in which the main viewport is drawn in 3D. */
ViewportState Eligible()
{
	ViewportState state;
	state.kind = ViewportKind::MainWorld;
	state.is_principal_game_viewport = true;
	state.renderer_active = true;
	state.normal_game = true;
	return state;
}

}

TEST_CASE("W09-044 Classic viewport work is skipped only during eligible live GUI collection")
{
	for (ViewportKind kind : ALL_KINDS) for (unsigned mask = 0; mask < 32; ++mask) {
		const ViewportState state{kind, bool(mask & 1), bool(mask & 2), bool(mask & 4), bool(mask & 8), bool(mask & 16)};
		for (bool collecting : {false, true}) {
			const bool skip = collecting && kind == ViewportKind::MainWorld && mask == 7;
			CHECK(World3D::ShouldDrawClassicViewport(state, collecting) == !skip);
		}
	}
}

TEST_CASE("W05-002 every window state has a deterministic answer")
{
	/* The whole product of kind against the five booleans: 320 states, each
	 * answered once and the same way every time. */
	size_t states = 0;
	size_t in_3d = 0;
	for (ViewportKind kind : ALL_KINDS) {
		for (int principal = 0; principal < 2; ++principal) {
			for (int active = 0; active < 2; ++active) {
				for (int normal = 0; normal < 2; ++normal) {
					for (int shaded = 0; shaded < 2; ++shaded) {
						for (int zero = 0; zero < 2; ++zero) {
							ViewportState state;
							state.kind = kind;
							state.is_principal_game_viewport = principal == 1;
							state.renderer_active = active == 1;
							state.normal_game = normal == 1;
							state.shaded = shaded == 1;
							state.zero_area = zero == 1;

							const ViewportPresentation answer = PresentationFor(state);
							/* Deterministic: asking twice gives the same answer. */
							CHECK(PresentationFor(state) == answer);
							CHECK((answer == ViewportPresentation::World3D) == IsWorld3DViewport(state));
							++states;
							if (answer == ViewportPresentation::World3D) ++in_3d;
						}
					}
				}
			}
		}
	}
	CHECK(states == ALL_KINDS.size() * 32);
	/* Exactly one combination is 3D: the main world viewport, principal,
	 * renderer active, normal game, not shaded, with area. */
	CHECK(in_3d == 1);
}

TEST_CASE("W05-002 only the principal main viewport becomes 3D")
{
	CHECK(IsWorld3DViewport(Eligible()));

	/* Every other kind stays classic even with everything else eligible. */
	for (ViewportKind kind : ALL_KINDS) {
		if (kind == ViewportKind::MainWorld) continue;
		ViewportState state = Eligible();
		state.kind = kind;
		INFO(ViewportKindName(kind));
		CHECK(PresentationFor(state) == ViewportPresentation::Classic);
		CHECK_FALSE(KindCanEverBe3D(kind));
	}
	CHECK(KindCanEverBe3D(ViewportKind::MainWorld));

	/* A copy of the main viewport in another window is not the principal one. */
	ViewportState copy = Eligible();
	copy.is_principal_game_viewport = false;
	CHECK(PresentationFor(copy) == ViewportPresentation::Classic);
}

TEST_CASE("W05-002 the suppressing facts each hold the viewport classic")
{
	for (const auto &[name, mutate] : std::initializer_list<std::pair<const char *, void (*)(ViewportState &)>>{
		{"renderer off", [](ViewportState &state) { state.renderer_active = false; }},
		{"not a normal game", [](ViewportState &state) { state.normal_game = false; }},
		{"window shaded", [](ViewportState &state) { state.shaded = true; }},
		{"no area", [](ViewportState &state) { state.zero_area = true; }},
	}) {
		ViewportState state = Eligible();
		mutate(state);
		INFO(name);
		CHECK(PresentationFor(state) == ViewportPresentation::Classic);
	}

	/* And with all of them cleared again it is 3D once more. */
	CHECK(IsWorld3DViewport(Eligible()));
}

TEST_CASE("W05-002 the intro, the editor and the loading screen stay classic")
{
	/* The states a player passes through before and around a game: none of
	 * them is the principal game viewport, so none is ever 3D. */
	for (ViewportKind kind : {ViewportKind::IntroOrMenu, ViewportKind::ScenarioEditor, ViewportKind::LoadingScreen}) {
		ViewportState state = Eligible();
		state.kind = kind;
		INFO(ViewportKindName(kind));
		CHECK(PresentationFor(state) == ViewportPresentation::Classic);
	}

	/* A main viewport during generation is classic too: there is no running
	 * game behind it yet. */
	ViewportState generating = Eligible();
	generating.normal_game = false;
	CHECK(PresentationFor(generating) == ViewportPresentation::Classic);
}

TEST_CASE("W05-002 every kind and presentation has a distinct, non-empty name")
{
	std::set<std::string_view> names;
	for (ViewportKind kind : ALL_KINDS) {
		names.insert(ViewportKindName(kind));
		CHECK_FALSE(ViewportKindName(kind).empty());
	}
	CHECK(names.size() == ALL_KINDS.size());
	CHECK(ViewportPresentationName(ViewportPresentation::Classic) == "classic");
	CHECK(ViewportPresentationName(ViewportPresentation::World3D) == "world3d");
}
