/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file world3d_material_descriptor.cpp Neutral material defaults and validation. */

#include "../world3d/scene/material_descriptor.h"
#include "../3rdparty/catch2/catch.hpp"
#include <limits>

using namespace World3D::Scene;

TEST_CASE("W08-002 neutral default is opaque white without texture")
{
	const MaterialDescriptor material;
	CHECK(ValidateMaterialDescriptor(material));
	CHECK(material.mode == MaterialMode::Opaque);
	CHECK(material.base_colour == std::array<float, 4>{1, 1, 1, 1});
	CHECK_FALSE(material.texture.IsValid());
	CHECK(material.roughness == 0.5f);
	CHECK(material.metalness == 0);
	CHECK(material.alpha_cutoff == 0.5f);
	CHECK_FALSE(material.double_sided);
	CHECK(material.cast_shadows);
	CHECK(material.receive_shadows);
}

TEST_CASE("W08-002 mode validation matches independent byte table")
{
	for (unsigned mode = 0; mode < 256; ++mode) {
		MaterialDescriptor material; material.mode = static_cast<MaterialMode>(mode);
		INFO("mode=" << mode);
		CHECK(ValidateMaterialDescriptor(material) == (mode < 4));
	}
}

static float &Scalar(MaterialDescriptor &material, unsigned component)
{
	if (component < 4) return material.base_colour[component];
	if (component == 4) return material.roughness;
	if (component == 5) return material.metalness;
	return material.alpha_cutoff;
}

TEST_CASE("W08-002 normalized scalars accept endpoints and reject invalid values")
{
	for (unsigned component = 0; component < 7; ++component) {
		for (float value : {0.0f, 1.0f}) {
			MaterialDescriptor material; Scalar(material, component) = value;
			CHECK(ValidateMaterialDescriptor(material));
		}
		for (float value : {-0.001f, 1.001f, std::numeric_limits<float>::quiet_NaN(),
			std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()}) {
			MaterialDescriptor material; Scalar(material, component) = value;
			INFO("component=" << component);
			CHECK_FALSE(ValidateMaterialDescriptor(material));
		}
	}
}

TEST_CASE("W08-002 all modes accept explicit render flags and texture reference")
{
	for (MaterialMode mode : {MaterialMode::Opaque, MaterialMode::Cutout, MaterialMode::Transparent, MaterialMode::Emissive}) {
		MaterialDescriptor material; material.mode = mode;
		material.double_sided = true; material.cast_shadows = false; material.receive_shadows = false;
		material.texture = World3D::Backend::TextureHandle::FromValue(0x70000000bULL);
		material.base_colour = {0.2f, 0.4f, 0.6f, 0.5f};
		CHECK(ValidateMaterialDescriptor(material));
	}
}

TEST_CASE("W08-002 descriptor copy owns values but not texture lifetime")
{
	MaterialDescriptor captured;
	{
		MaterialDescriptor source;
		source.mode = MaterialMode::Cutout; source.base_colour = {0.2f, 0.4f, 0.6f, 0.5f};
		source.texture = World3D::Backend::TextureHandle::FromValue(0x70000000bULL);
		source.roughness = 0.25f; source.metalness = 0.75f; source.alpha_cutoff = 0.125f;
		source.double_sided = true; source.cast_shadows = false; source.receive_shadows = false;
		captured = source; source = {};
	}
	CHECK(ValidateMaterialDescriptor(captured));
	CHECK(captured.mode == MaterialMode::Cutout);
	CHECK(captured.base_colour == std::array<float, 4>{0.2f, 0.4f, 0.6f, 0.5f});
	CHECK(captured.texture.Value() == 0x70000000bULL);
	CHECK(captured.roughness == 0.25f);
	CHECK(captured.metalness == 0.75f);
	CHECK(captured.alpha_cutoff == 0.125f);
	CHECK(captured.double_sided);
	CHECK_FALSE(captured.cast_shadows);
	CHECK_FALSE(captured.receive_shadows);
}

TEST_CASE("W44-008 indexed material descriptor preserves an optional typed palette reference")
{
	MaterialDescriptor source;
	CHECK_FALSE(source.palette_texture.IsValid());
	CHECK(ValidateMaterialDescriptor(source));
	source.texture = World3D::Backend::TextureHandle::FromValue(0x70000000bULL);
	source.palette_texture = World3D::Backend::TextureHandle::FromValue(0x80000000cULL);
	auto captured = source;
	source = {};
	CHECK(ValidateMaterialDescriptor(captured));
	CHECK(captured.texture.Value() == 0x70000000bULL);
	CHECK(captured.palette_texture.Value() == 0x80000000cULL);
	CHECK_FALSE(source.palette_texture.IsValid());
}
