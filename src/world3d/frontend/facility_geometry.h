/* OpenTTD-3D, GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_FACILITY_GEOMETRY_H
#define WORLD3D_FRONTEND_FACILITY_GEOMETRY_H
#include <memory>
#include <vector>
#include "../scene/mesh_descriptor.h"
#include "../snapshot/object_key.h"
namespace World3D::Frontend {
/** One run of faces sharing a material, so a mesh can carry several textures. */
struct FacilityMaterialGroup {
	uint32_t first_index=0,index_count=0;
	uint8_t material=0; ///< Authored palette slot the run was drawn with; the texture binding keys off it.
	bool operator==(const FacilityMaterialGroup &) const = default;
};
struct FacilityModel {
	RenderObjectKey key;uint32_t x=0,y=0;Scene::MeshDescriptor mesh;uint64_t signature=0;
	RenderObjectKey inspection_key{}; ///< Invalid uses render key; owned ground can inspect its native industry/object.
	std::vector<FacilityMaterialGroup> groups; ///< Empty keeps the single-material mesh; otherwise an exact ordered partition of mesh.indices.
	uint16_t surface_sprite=0; ///< Single non-remapped native upper sprite; zero for mixed/undeclared bodies.
	std::shared_ptr<const Scene::MeshDescriptor> catalog; ///< Finished mesh in the catalog atlas; mesh stays empty then.
	uint8_t palette=0; ///< Catalog palette: 1 to 16 is a company colour.
	bool terrain=false; ///< Ground under a house, picked as terrain.
};
}
#endif
