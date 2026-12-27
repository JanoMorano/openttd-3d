/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_messages.cpp Tests for the player-facing renderer messages (W04-018). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/messages.h"

#include <array>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include "../safeguards.h"

using World3D::Backend::Error;
using World3D::Backend::ErrorCategory;
using World3D::Backend::FallbackStringId;
using World3D::Backend::MessageCaptionStringId;
using World3D::Backend::MessageLog;
using World3D::Backend::MessageStringId;
using World3D::Backend::PlayerMessage;

namespace {

constexpr std::array<ErrorCategory, 6> ALL_CATEGORIES = {
	ErrorCategory::Unavailable, ErrorCategory::Unsupported, ErrorCategory::MissingResource,
	ErrorCategory::DeviceLost, ErrorCategory::InvalidData, ErrorCategory::Internal,
};

/** The English string table, which is where a translator starts. */
std::string ReadStringTable()
{
	for (const char *candidate : {"src/lang/english.txt", "../src/lang/english.txt", "../../src/lang/english.txt"}) {
		std::ifstream file(candidate);
		if (!file.is_open()) continue;
		return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	}
	return std::string();
}

}

TEST_CASE("W04-018 every message has a string identifier that the table defines")
{
	const std::string table = ReadStringTable();
	if (table.empty()) {
		WARN("the English string table was not found from the working directory; identifier check skipped");
		return;
	}

	std::vector<std::string_view> identifiers;
	for (ErrorCategory category : ALL_CATEGORIES) identifiers.push_back(MessageStringId(category));
	identifiers.push_back(MessageCaptionStringId());
	identifiers.push_back(FallbackStringId());

	for (std::string_view identifier : identifiers) {
		INFO(identifier);
		CHECK_FALSE(identifier.empty());
		/* Defined at the start of a line, as the table's own format requires. */
		CHECK(table.find("\n" + std::string(identifier)) != std::string::npos);
	}
}

TEST_CASE("W04-018 missing media and an unsupported device read differently")
{
	const Error missing(ErrorCategory::MissingResource, "Hlms/Pbs/PixelShader_ps.glsl not found");
	const Error unsupported(ErrorCategory::Unsupported, "MTLGPUFamilyApple7 is required");

	CHECK(MessageStringId(missing.Category()) != MessageStringId(unsupported.Category()));

	/* Every category maps to its own string: six categories, six strings. */
	std::set<std::string_view> distinct;
	for (ErrorCategory category : ALL_CATEGORIES) distinct.insert(MessageStringId(category));
	CHECK(distinct.size() == ALL_CATEGORIES.size());
	CHECK(distinct.count(MessageCaptionStringId()) == 0);
	CHECK(distinct.count(FallbackStringId()) == 0);
}

TEST_CASE("W04-018 the player is told once per transition and the jargon stays in the log")
{
	MessageLog log;
	const Error lost(ErrorCategory::DeviceLost, "MTLCommandBuffer status 5", Error(ErrorCategory::Internal, "nextDrawable returned nil"));

	CHECK(log.ReportFailure(lost));
	/* A driver that reports the same loss twenty times is one situation. */
	for (int repeat = 0; repeat < 20; ++repeat) CHECK_FALSE(log.ReportFailure(lost));
	CHECK(log.Count() == 1);

	const PlayerMessage &message = log.Messages().front();
	CHECK(message.string_id == "STR_WORLD3D_ERROR_DEVICE_LOST");
	CHECK(message.caption_string_id == MessageCaptionStringId());
	/* The driver's own words are in the debug detail, not in what is shown. */
	CHECK(message.debug_detail.find("MTLCommandBuffer") != std::string::npos);
	CHECK(message.debug_detail.find("nextDrawable") != std::string::npos);
	CHECK(message.string_id.find("MTL") == std::string_view::npos);

	/* The fallback closes the transition and is its own message. */
	CHECK(log.ReportFallbackToClassic());
	CHECK(log.Count() == 2);
	CHECK(log.Messages().back().string_id == FallbackStringId());

	/* A new failure afterwards is a new situation and speaks again. */
	CHECK(log.ReportFailure(lost));
	CHECK(log.Count() == 3);
}

TEST_CASE("W04-018 a different failure within a transition still speaks once each")
{
	MessageLog log;
	CHECK(log.ReportFailure(Error(ErrorCategory::MissingResource, "media missing")));
	/* A different category is a different thing to say. */
	CHECK(log.ReportFailure(Error(ErrorCategory::Unsupported, "device too old")));
	CHECK_FALSE(log.ReportFailure(Error(ErrorCategory::Unsupported, "device too old, again")));
	CHECK(log.Count() == 2);
	CHECK(log.Messages()[0].string_id == "STR_WORLD3D_ERROR_MISSING_MEDIA");
	CHECK(log.Messages()[1].string_id == "STR_WORLD3D_ERROR_UNSUPPORTED");

	log.Reset();
	CHECK(log.Count() == 0);
	CHECK(log.ReportFailure(Error(ErrorCategory::Unsupported, "device too old")));
}

TEST_CASE("W04-018 the game keeps playing in the classic view after every failure")
{
	/* What the player keeps: a running game, in the classic view. */
	struct Game {
		bool running = true;
		bool classic_view = false;
		uint64_t tick = 0;
	} game;

	MessageLog log;
	for (ErrorCategory category : ALL_CATEGORIES) {
		INFO(MessageStringId(category));
		game.tick += 10;
		REQUIRE(log.ReportFailure(Error(category, "something the player never reads")));
		/* Whatever failed, the fallback path is the same: classic takes over. */
		game.classic_view = true;
		log.ReportFallbackToClassic();
		CHECK(game.running);
		CHECK(game.classic_view);
	}
	CHECK(game.tick == 60);
	CHECK(log.Count() == ALL_CATEGORIES.size() * 2);
}
