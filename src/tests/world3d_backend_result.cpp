/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_result.cpp Tests for the World3D backend result and error types (W04-001). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/result.h"

#include <array>
#include <string>

#include "../safeguards.h"

using World3D::Backend::Error;
using World3D::Backend::ErrorCategory;
using World3D::Backend::ErrorCategoryName;
using World3D::Backend::ErrorCategorySummary;
using World3D::Backend::Failure;
using World3D::Backend::Result;
using World3D::Backend::Status;

namespace {

/** The stable set; a backend maps its own failures onto exactly these. */
constexpr std::array<ErrorCategory, 6> ALL_CATEGORIES = {
	ErrorCategory::Unavailable,
	ErrorCategory::Unsupported,
	ErrorCategory::MissingResource,
	ErrorCategory::DeviceLost,
	ErrorCategory::InvalidData,
	ErrorCategory::Internal,
};

}

TEST_CASE("W04-001 every category has a distinct name and a non-empty summary")
{
	std::vector<std::string_view> names;
	for (ErrorCategory category : ALL_CATEGORIES) {
		const std::string_view name = ErrorCategoryName(category);
		CHECK_FALSE(name.empty());
		CHECK_FALSE(ErrorCategorySummary(category).empty());
		names.push_back(name);
	}
	std::sort(names.begin(), names.end());
	CHECK(std::adjacent_find(names.begin(), names.end()) == names.end());
}

TEST_CASE("W04-001 an error preserves its category and message")
{
	for (ErrorCategory category : ALL_CATEGORIES) {
		const Error error(category, "the call failed");
		CHECK(error.Category() == category);
		CHECK(error.Message() == "the call failed");
		CHECK(error.Cause() == nullptr);
		CHECK(error.Depth() == 1);
	}
}

TEST_CASE("W04-001 both renderings are non-empty for every category")
{
	for (ErrorCategory category : ALL_CATEGORIES) {
		const Error error(category, "surface creation failed");
		CHECK_FALSE(error.UserMessage().empty());
		CHECK_FALSE(error.DebugMessage().empty());
		/* The user rendering names the situation, not the category identifier. */
		CHECK(error.UserMessage().find(ErrorCategorySummary(category)) == 0);
		CHECK(error.UserMessage().find("surface creation failed") != std::string::npos);
		/* The debug rendering names the category and keeps the message. */
		CHECK(error.DebugMessage().find(ErrorCategoryName(category)) != std::string::npos);
		CHECK(error.DebugMessage().find("surface creation failed") != std::string::npos);
	}
	/* An empty message still renders: the category alone says something. */
	const Error bare(ErrorCategory::Internal, "");
	CHECK(bare.UserMessage() == std::string(ErrorCategorySummary(ErrorCategory::Internal)));
	CHECK_FALSE(bare.DebugMessage().empty());
}

TEST_CASE("W04-001 a cause chain keeps every layer in order")
{
	const Error root(ErrorCategory::MissingResource, "Hlms/Pbs/PixelShader_ps.glsl not found");
	const Error middle(ErrorCategory::Internal, "HLMS registration failed", root);
	const Error top(ErrorCategory::Unavailable, "backend initialisation failed", middle);

	CHECK(top.Depth() == 3);
	CHECK(top.Category() == ErrorCategory::Unavailable);
	REQUIRE(top.Cause() != nullptr);
	CHECK(top.Cause()->Category() == ErrorCategory::Internal);
	REQUIRE(top.Cause()->Cause() != nullptr);
	CHECK(top.Cause()->Cause()->Category() == ErrorCategory::MissingResource);
	CHECK(top.Cause()->Cause()->Message() == "Hlms/Pbs/PixelShader_ps.glsl not found");
	CHECK(top.Cause()->Cause()->Cause() == nullptr);

	/* Nothing is truncated: every message and category reaches the log. */
	const std::string debug = top.DebugMessage();
	for (const Error *error = &top; error != nullptr; error = error->Cause()) {
		CHECK(debug.find(error->Message()) != std::string::npos);
		CHECK(debug.find(ErrorCategoryName(error->Category())) != std::string::npos);
	}
	CHECK(debug.find("unavailable") < debug.find("internal"));
	CHECK(debug.find("internal") < debug.find("missing-resource"));

	/* The user rendering stays at the outermost layer. */
	CHECK(top.UserMessage().find("HLMS registration failed") == std::string::npos);
}

TEST_CASE("W04-001 copying an error preserves the whole chain")
{
	const Error original(ErrorCategory::DeviceLost, "present failed", Error(ErrorCategory::Internal, "drawable was nil"));
	const Error copy = original;
	CHECK(copy.Depth() == original.Depth());
	CHECK(copy.DebugMessage() == original.DebugMessage());
	REQUIRE(copy.Cause() != nullptr);
	CHECK(copy.Cause()->Message() == "drawable was nil");
}

TEST_CASE("W04-001 a status is either success or exactly one error")
{
	const Status ok = Status::Ok();
	CHECK(ok.IsOk());
	CHECK(static_cast<bool>(ok));

	const Status failed = Failure(ErrorCategory::Unsupported, "MSAA 16 is not available");
	CHECK_FALSE(failed.IsOk());
	CHECK_FALSE(static_cast<bool>(failed));
	CHECK(failed.GetError().Category() == ErrorCategory::Unsupported);
	CHECK(failed.GetError().Message() == "MSAA 16 is not available");

	const Status nested = Failure(ErrorCategory::Unavailable, "no Metal device", Error(ErrorCategory::Internal, "device query failed"));
	REQUIRE_FALSE(nested.IsOk());
	CHECK(nested.GetError().Depth() == 2);
	CHECK(nested.GetError().Cause()->Category() == ErrorCategory::Internal);
}

TEST_CASE("W04-001 a result carries either a value or an error")
{
	const Result<int> value(42);
	CHECK(value.IsOk());
	CHECK(value.Value() == 42);
	CHECK(value.ValueOr(7) == 42);

	const Result<int> failed(Error(ErrorCategory::InvalidData, "drawable size was zero"));
	CHECK_FALSE(failed.IsOk());
	CHECK(failed.GetError().Category() == ErrorCategory::InvalidData);
	CHECK(failed.ValueOr(7) == 7);

	/* A moved-in value is carried, not copied away from the caller. */
	Result<std::string> owned(std::string("Metal"));
	REQUIRE(owned.IsOk());
	CHECK(owned.Value() == "Metal");
	owned.Value() += "-1.0";
	CHECK(owned.Value() == "Metal-1.0");
}
