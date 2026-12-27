/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file catalog_pack.h Approved object-catalog models, compiled by tools/world3d/compile-catalog-pack.mjs. */
#ifndef WORLD3D_CONTENT_CATALOG_PACK_H
#define WORLD3D_CONTENT_CATALOG_PACK_H

#include "../backend/result.h"
#include "../scene/mesh_descriptor.h"
#include "../scene/texture_descriptor.h"
#include <filesystem>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace World3D::Content {

struct CatalogVertex { Vec3 position; std::array<float, 2> uv; };
static_assert(sizeof(CatalogVertex) == 20);
/** Part of the pack; it lives as long as the pack does. */
struct CatalogMesh {
	std::span<const CatalogVertex> vertices;
	std::span<const uint16_t> indices;
	Bounds3 bounds;
	bool Empty() const { return this->indices.empty(); }
};
/** Meshes stand on y=0 in game axes; one unit is one tile. Vehicles keep their middle at 0.5,0.5. */
struct CatalogModel {
	CatalogMesh body;
	CatalogMesh ground; ///< Flat tile picture under the body.
	CatalogMesh track;  ///< The ordinary rails drawn into a facility; the game lays its own rail type. Of a tunnel: the mound over its bore.
	CatalogMesh legs;   ///< Bridge supports, from the deck at 0 down one quarter tile.
};
struct CatalogPack {
	Scene::TextureDescriptor indices; ///< One atlas of game palette indices for every model.
	std::vector<CatalogVertex> vertices;
	std::vector<uint16_t> triangles;
	std::map<std::string, CatalogModel, std::less<>> models;
	std::map<std::string, const CatalogModel *, std::less<>> states; ///< Native object and state, for example "industry/30/2".
	std::vector<bool> recoloured; ///< Industry tile * 4 + step whose picture takes the industry's colour.
	std::array<float, 2> white{}; ///< Middle of a white pixel for shapes coloured by their vertices.
	uint64_t digest = 0;
	CatalogPack() = default;
	CatalogPack(const CatalogPack &) = delete;
	CatalogPack &operator=(const CatalogPack &) = delete;
	/** Model of a native state, or nothing. */
	const CatalogModel *State(std::string_view name) const { const auto at = this->states.find(name); return at == this->states.end() ? nullptr : at->second; }
	const CatalogModel *Model(std::string_view name) const { const auto at = this->models.find(name); return at == this->models.end() ? nullptr : &at->second; }
};
/** Every size is checked against the file before memory is reserved for it. */
Backend::Result<std::shared_ptr<const CatalogPack>> ReadCatalogPack(std::string_view bytes);

/** 32-bit pictures for the models of catalog-hires.pack, without their largest steps. Written by tools/world3d/build-hires-catalog.py. */
Backend::Result<Scene::TextureDescriptor> ReadCatalogPictures(const std::filesystem::path &path, uint32_t skipped_steps);

} // namespace World3D::Content
#endif /* WORLD3D_CONTENT_CATALOG_PACK_H */
