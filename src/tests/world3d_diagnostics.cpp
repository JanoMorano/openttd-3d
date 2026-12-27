/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_diagnostics.cpp Tests for the World3D section of crash logs and support dumps (W03-012). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"

#include "../survey.h"
#ifdef WITH_WORLD3D
#	include "../world3d/diagnostics.h"
#endif /* WITH_WORLD3D */

#include "../safeguards.h"

#ifdef WITH_WORLD3D

TEST_CASE("World3D support dump contains every backend field")
{
	World3D::SetBackendDiagnostics({"OGRE-Next", "3.0.0", "75643c3997f5b6d2aa1d7bd8400b9be6736d9908", "Metal", "Apple M4 Max", true, "on, presenting"});
	nlohmann::json survey;
	SurveyWorld3D(survey);
	World3D::ClearBackendDiagnostics();

	CHECK(survey["status"] == "World3D enabled");
	const nlohmann::json &backend = survey["backend"];
	CHECK(backend["name"] == "OGRE-Next");
	CHECK(backend["version"] == "3.0.0");
	CHECK(backend["commit"] == "75643c3997f5b6d2aa1d7bd8400b9be6736d9908");
	CHECK(backend["api"] == "Metal");
	CHECK(backend["adapter"] == "Apple M4 Max");
	CHECK(backend["validation"] == true);
	/* W04-013/W04-014 publish the pacing and suspension state here too. */
	CHECK(backend["presentation"] == "on, presenting");
	CHECK(backend.size() == 7);
}

TEST_CASE("World3D support dump reports when no backend is active")
{
	World3D::ClearBackendDiagnostics();
	nlohmann::json survey;
	SurveyWorld3D(survey);
	CHECK(survey["status"] == "World3D enabled, no active backend");
	CHECK_FALSE(survey.contains("backend"));
}

#else

TEST_CASE("World3D support dump reports a disabled build")
{
	nlohmann::json survey;
	SurveyWorld3D(survey);
	CHECK(survey["status"] == "World3D disabled");
	CHECK(survey.size() == 1);
}

#endif /* WITH_WORLD3D */
