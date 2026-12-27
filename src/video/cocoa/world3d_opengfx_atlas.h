/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_OPENGFX_ATLAS_H
#define WORLD3D_OPENGFX_ATLAS_H
#include "../../world3d/backend/result.h"
#include "../../world3d/scene/texture_descriptor.h"
#include "../../world3d/snapshot/schema.h"
#include "../../world3d/package_root.h"
#include "../../world3d/frontend/facility_surface.h"
#include <array>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace World3D {
struct OpenGfxAtlasPatch {
	std::string id,family,material,state,surface,context;
	std::vector<uint8_t> climates;
	uint32_t source_sprite=0,source_variant=0;
	std::string source_namespace;
	Snapshot::IndexedDrawMode draw_mode=Snapshot::IndexedDrawMode::Unsupported;
	bool company2=false;
	std::array<uint32_t,4> source_rect{},atlas_rect{};
	std::array<float,4> uv_rect{};
	bool operator==(const OpenGfxAtlasPatch &) const = default;
};
struct OpenGfxAtlas {
	Scene::TextureDescriptor rgba,coverage,indices,classes;
	std::vector<OpenGfxAtlasPatch> patches;
	std::string manifest;
	std::string manifest_sha256;
};
Backend::Result<OpenGfxAtlas> DecodeOpenGfxAtlas(std::string_view,const std::array<std::span<const uint8_t>,4>&);
Backend::Result<OpenGfxAtlas> LoadOpenGfxAtlas(const PackageRootResolver&);
Backend::Result<OpenGfxAtlasPatch> AdmitGrassAtlas(const OpenGfxAtlas &, const Snapshot::GrassSpriteSource &, uint64_t expected_source_epoch);
Backend::Result<Frontend::FacilitySurfaceAtlas> AdmitFacilityAtlas(const OpenGfxAtlas &,const Frontend::FacilitySurfaceBindings &,const Scene::MaterialDescriptor &);
}
#endif
