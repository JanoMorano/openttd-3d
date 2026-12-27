/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file world3d_opengl.cpp Offscreen OpenGL smoke test for World3D. */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl3.h>
#include <dlfcn.h>

#include "../world3d/renderer.h"
#include "../world3d/world3d.h"

#include "../clear_map.h"
#include "../gfx_type.h"
#include "../map_func.h"
#include "../rail_map.h"
#include "../road.h"
#include "../road_map.h"
#include "../tree_map.h"
#include "../water_map.h"

#include "../safeguards.h"

namespace World3D {

static constexpr int SMOKE_SIZE = 512;
static constexpr int OSMESA_FORMAT = 0x22;
static constexpr int OSMESA_DEPTH_BITS = 0x30;
static constexpr int OSMESA_PROFILE = 0x33;
static constexpr int OSMESA_CORE_PROFILE = 0x34;
static constexpr int OSMESA_CONTEXT_MAJOR_VERSION = 0x36;
static constexpr int OSMESA_CONTEXT_MINOR_VERSION = 0x37;

template <typename T>
static T LoadFunction(void *library, const char *name)
{
	return reinterpret_cast<T>(dlsym(library, name));
}

static OpenGLFunctions MakeOpenGLFunctions(void *library)
{
	return {
		LoadFunction<decltype(&glEnable)>(library, "glEnable"),
		LoadFunction<decltype(&glDisable)>(library, "glDisable"),
		LoadFunction<decltype(&glDepthFunc)>(library, "glDepthFunc"),
		LoadFunction<decltype(&glViewport)>(library, "glViewport"),
		LoadFunction<decltype(&glClearColor)>(library, "glClearColor"),
		LoadFunction<decltype(&glClear)>(library, "glClear"),
		LoadFunction<decltype(&glDrawArrays)>(library, "glDrawArrays"),
		LoadFunction<decltype(&glDrawArraysInstanced)>(library, "glDrawArraysInstanced"),
		LoadFunction<decltype(&glGenBuffers)>(library, "glGenBuffers"),
		LoadFunction<decltype(&glDeleteBuffers)>(library, "glDeleteBuffers"),
		LoadFunction<decltype(&glBindBuffer)>(library, "glBindBuffer"),
		LoadFunction<decltype(&glBufferData)>(library, "glBufferData"),
		LoadFunction<decltype(&glGenVertexArrays)>(library, "glGenVertexArrays"),
		LoadFunction<decltype(&glDeleteVertexArrays)>(library, "glDeleteVertexArrays"),
		LoadFunction<decltype(&glBindVertexArray)>(library, "glBindVertexArray"),
		LoadFunction<decltype(&glCreateProgram)>(library, "glCreateProgram"),
		LoadFunction<decltype(&glDeleteProgram)>(library, "glDeleteProgram"),
		LoadFunction<decltype(&glLinkProgram)>(library, "glLinkProgram"),
		LoadFunction<decltype(&glUseProgram)>(library, "glUseProgram"),
		LoadFunction<decltype(&glGetProgramiv)>(library, "glGetProgramiv"),
		LoadFunction<decltype(&glCreateShader)>(library, "glCreateShader"),
		LoadFunction<decltype(&glDeleteShader)>(library, "glDeleteShader"),
		LoadFunction<decltype(&glShaderSource)>(library, "glShaderSource"),
		LoadFunction<decltype(&glCompileShader)>(library, "glCompileShader"),
		LoadFunction<decltype(&glAttachShader)>(library, "glAttachShader"),
		LoadFunction<decltype(&glGetShaderiv)>(library, "glGetShaderiv"),
		LoadFunction<decltype(&glGetUniformLocation)>(library, "glGetUniformLocation"),
		LoadFunction<decltype(&glUniformMatrix4fv)>(library, "glUniformMatrix4fv"),
		LoadFunction<decltype(&glUniform1i)>(library, "glUniform1i"),
		LoadFunction<decltype(&glGetAttribLocation)>(library, "glGetAttribLocation"),
		LoadFunction<decltype(&glEnableVertexAttribArray)>(library, "glEnableVertexAttribArray"),
		LoadFunction<decltype(&glVertexAttribPointer)>(library, "glVertexAttribPointer"),
		LoadFunction<decltype(&glVertexAttribDivisor)>(library, "glVertexAttribDivisor"),
		LoadFunction<decltype(&glBindFragDataLocation)>(library, "glBindFragDataLocation"),
	};
}

static void WritePPM(const char *path, const std::vector<uint8_t> &pixels)
{
	if (path == nullptr) return;
	FILE *file = std::fopen(path, "wb");
	if (file == nullptr) return;
	static constexpr char header[] = "P6\n512 512\n255\n";
	std::fwrite(header, 1, sizeof(header) - 1, file);
	for (int y = SMOKE_SIZE - 1; y >= 0; --y) {
		for (int x = 0; x < SMOKE_SIZE; ++x) {
			const uint8_t *pixel = &pixels[(y * SMOKE_SIZE + x) * 4];
			std::fwrite(pixel, 1, 3, file);
		}
	}
	std::fclose(file);
}

static size_t CountPixels(const std::vector<uint8_t> &pixels, const std::function<bool(uint8_t, uint8_t, uint8_t)> &matches)
{
	size_t count = 0;
	for (size_t offset = 0; offset < pixels.size(); offset += 4) {
		if (matches(pixels[offset], pixels[offset + 1], pixels[offset + 2])) ++count;
	}
	return count;
}

TEST_CASE("World3D OpenGL renders terrain materials and the empty-scene triangle")
{
	void *library = dlopen("/opt/X11/lib/libOSMesa.8.dylib", RTLD_NOW | RTLD_LOCAL);
	if (library == nullptr) library = dlopen("libOSMesa.8.dylib", RTLD_NOW | RTLD_LOCAL);
	if (library == nullptr) {
		WARN("OSMesa is unavailable; skipping the optional offscreen OpenGL smoke check");
		return;
	}
	using OSMesaContext = void *;
	using CreateContext = OSMesaContext (*)(const int *, OSMesaContext);
	using MakeCurrent = GLboolean (*)(OSMesaContext, void *, GLenum, GLsizei, GLsizei);
	using DestroyContext = void (*)(OSMesaContext);
	const CreateContext create_context = LoadFunction<CreateContext>(library, "OSMesaCreateContextAttribs");
	const MakeCurrent make_current = LoadFunction<MakeCurrent>(library, "OSMesaMakeCurrent");
	const DestroyContext destroy_context = LoadFunction<DestroyContext>(library, "OSMesaDestroyContext");
	const auto finish = LoadFunction<decltype(&glFinish)>(library, "glFinish");
	REQUIRE(create_context != nullptr);
	REQUIRE(make_current != nullptr);
	REQUIRE(destroy_context != nullptr);
	REQUIRE(finish != nullptr);

	const int attributes[] = {
		OSMESA_FORMAT, GL_RGBA,
		OSMESA_DEPTH_BITS, 24,
		OSMESA_PROFILE, OSMESA_CORE_PROFILE,
		OSMESA_CONTEXT_MAJOR_VERSION, 3,
		OSMESA_CONTEXT_MINOR_VERSION, 2,
		0,
	};
	OSMesaContext context = create_context(attributes, nullptr);
	REQUIRE(context != nullptr);
	std::vector<uint8_t> pixels(SMOKE_SIZE * SMOKE_SIZE * 4);
	REQUIRE(make_current(context, pixels.data(), GL_UNSIGNED_BYTE, SMOKE_SIZE, SMOKE_SIZE) == GL_TRUE);

	Map::Allocate(64, 64);
	ResetRoadTypes();
	for (uint32_t y = 0; y < Map::MaxY(); ++y) {
		for (uint32_t x = 0; x < Map::MaxX(); ++x) {
			const int distance = std::max(std::abs(static_cast<int>(x) - 32), std::abs(static_cast<int>(y) - 25));
			SetTileHeight(TileXY(x, y), static_cast<uint8_t>(std::max(8 - distance, 0)));
			MakeClear(TileXY(x, y), ClearGround::Grass, 0);
		}
	}
	for (uint32_t x = 18; x <= 46; ++x) MakeRoadNormal(TileXY(x, 27), ROAD_X, ROADTYPE_ROAD, INVALID_ROADTYPE, TownID::Invalid(), OWNER_NONE, OWNER_NONE);
	for (uint32_t x = 18; x <= 46; ++x) MakeRailNormal(TileXY(x, 32), OWNER_NONE, TrackBits{Track::X}, RAILTYPE_RAIL);
	SetHasSignals(TileXY(30, 32), true);
	SetPresentSignals(TileXY(30, 32), 0x03);
	SetSignalStates(TileXY(30, 32), 0x01);
	MakeRoadCrossing(TileXY(32, 27), OWNER_NONE, OWNER_NONE, OWNER_NONE, Axis::X, RAILTYPE_RAIL, ROADTYPE_ROAD, INVALID_ROADTYPE, TownID::Invalid());
	SetCrossingBarred(TileXY(32, 27), true);
	for (uint32_t x = 20; x <= 24; ++x) MakeTree(TileXY(x, 36), TREE_TEMPERATE, 4, TreeGrowthStage::Grown, TreeGround::Grass, 3);
	for (uint32_t x = 25; x <= 29; ++x) {
		MakeField(TileXY(x, 36), 2, IndustryID::Invalid());
		SetFence(TileXY(x, 36), DiagDirection::NW, 1);
	}
	for (uint32_t y = 19; y <= 23; ++y) {
		for (uint32_t x = 20; x <= 24; ++x) MakeSea(TileXY(x, y));
		for (uint32_t x = 39; x <= 43; ++x) SetTileType(TileXY(x, y), TileType::House);
	}

	if (IsActive()) HandleKeypress(WKC_ESC);
	Invalidate();
	SetRendererAvailable(true);
	REQUIRE(HandleKeypress(WKC_CTRL | WKC_F3));
	REQUIRE(IsActive());
	Update();

	{
		Renderer renderer;
		REQUIRE(renderer.Initialize(MakeOpenGLFunctions(library), SMOKE_SIZE, SMOKE_SIZE));
		REQUIRE(renderer.Draw());
		finish();
		WritePPM(std::getenv("WORLD3D_TERRAIN_PPM"), pixels);
		CHECK(CountPixels(pixels, [](uint8_t r, uint8_t g, uint8_t b) { return r < 100 && g > 100 && b < 100; }) > 1000);
		CHECK(CountPixels(pixels, [](uint8_t r, uint8_t g, uint8_t b) { return r < 120 && g < 120 && b < 120 && std::abs(r - g) < 12 && std::abs(g - b) < 12; }) > 20);
		CHECK(CountPixels(pixels, [](uint8_t r, uint8_t g, uint8_t b) { return r > 30 && r < 100 && g < 70 && b < 50; }) > 20);
		CHECK(CountPixels(pixels, [](uint8_t r, uint8_t g, uint8_t b) { return r < 80 && g < 140 && b > 150; }) > 20);
		CHECK(CountPixels(pixels, [](uint8_t r, uint8_t g, uint8_t b) { return r > 150 && g < 80 && b > 120; }) > 20);
		CHECK(CountPixels(pixels, [](uint8_t r, uint8_t g, uint8_t b) { return r < 40 && g > 80 && g < 140 && b < 50; }) > 20);
		CHECK(CountPixels(pixels, [](uint8_t r, uint8_t g, uint8_t b) { return r > 150 && g > 110 && b < 80; }) > 20);

		for (int step = 0; step < 80; ++step) REQUIRE(HandleKeypress('S'));
		Update();
		REQUIRE(renderer.Draw());
		finish();
		WritePPM(std::getenv("WORLD3D_TRIANGLE_PPM"), pixels);
		CHECK(CountPixels(pixels, [](uint8_t r, uint8_t g, uint8_t b) {
			return std::max({r, g, b}) - std::min({r, g, b}) > 40 && !(r < 100 && g > 100 && b < 100);
		}) > 10);
	}

	CHECK(HandleKeypress(WKC_ESC));
	SetRendererAvailable(false);
	Invalidate();
	destroy_context(context);
	dlclose(library);
}

} // namespace World3D
