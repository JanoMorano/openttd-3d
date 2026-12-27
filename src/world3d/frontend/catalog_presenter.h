/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file catalog_presenter.h Buildings, stations and other structures drawn with approved catalog models. */
#ifndef WORLD3D_FRONTEND_CATALOG_PRESENTER_H
#define WORLD3D_FRONTEND_CATALOG_PRESENTER_H
#include "facility_geometry.h"
#include "../content/catalog_pack.h"
#include "../scene/material_descriptor.h"
#include "../snapshot/snapshot_builder.h"
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
namespace World3D::Frontend {
/** Palette 0 shows the picture as drawn; 1 to 16 recolour it for a company colour. */
inline constexpr unsigned CATALOG_PALETTES=17;
struct CatalogArt {
	std::shared_ptr<const Content::CatalogPack> pack;
	std::array<Scene::MaterialDescriptor,CATALOG_PALETTES> materials;
};
/** Uploadable copy of one mesh. The pictures carry their own light, so every normal points up. */
Scene::MeshDescriptor CatalogDescriptor(const Content::CatalogMesh &);
/** State name of an industry tile, its building stage or animation step included. */
std::string CatalogIndustryState(const Snapshot::StructureRecord &);
/** State name of any structure, or nothing for one without a model. */
std::optional<std::string> CatalogStructureState(const Snapshot::StructureRecord &);
/** Palette of a company's property, or 0 for nobody's. */
uint8_t CatalogCompanyPalette(const Snapshot::PresentationState &,uint8_t owner);

/**
 * Selects the visible structures of a snapshot and joins the tiles of each into one mesh.
 * Unchanged chunks and unchanged structures are kept from the previous snapshot.
 */
class CatalogStructures {
public:
	/** Visible receives world-space bounds. Nothing means a structure the catalog cannot show. */
	std::optional<std::vector<FacilityModel>> Prepare(const Snapshot::WorldSnapshot &,const Content::CatalogPack &,const std::function<bool(const Bounds3 &)> &visible);
	void Clear() {this->chunks.clear();this->groups.clear();this->built.clear();this->epoch=0;}
private:
	struct Part {
		RenderObjectKey key,tile;
		const Content::CatalogModel *model=nullptr;
		const Content::CatalogModel *bare=nullptr; ///< Ground of an unfinished house.
		const Content::CatalogModel *track=nullptr; ///< Rails of the depot's own type.
		uint32_t x=0,y=0;
		float low=0,top=0,lift=0; ///< Lift separates a building site drawn in one piece from the slab below it.
		uint8_t width=1,length=1,owner=255,fixed_palette=0;
		float squeeze=1; ///< How much of its height above the platform a building keeps under a low bridge.
		bool ground=false,slab=false; ///< A slab is a separate object that never turns transparent.
		bool whole=false; ///< All tiles of the structure share one roof.
		uint64_t signature=0;
		Bounds3 bounds;
	};
	struct Chunk {
		std::shared_ptr<const std::vector<Snapshot::StructureRecord>> structures;
		std::shared_ptr<const std::vector<Snapshot::TerrainRecord>> terrain;
		std::shared_ptr<const std::vector<Snapshot::InfrastructureRecord>> infrastructure;
		std::vector<Part> parts;
		std::optional<Bounds3> bounds;
	};
	struct Built {uint64_t signature=0;std::vector<FacilityModel> models;bool used=false;};
	std::map<Snapshot::ChunkAddress,Chunk> chunks;
	std::map<RenderObjectKey,std::set<Snapshot::ChunkAddress>> groups; ///< Chunks that hold parts of a structure.
	std::map<RenderObjectKey,Built> built;
	uint64_t epoch=0;
	std::optional<std::vector<Part>> Read(const Snapshot::ChunkDomains &,Snapshot::ChunkAddress,const Content::CatalogPack &,uint32_t width,uint32_t height) const;
};
}
#endif
