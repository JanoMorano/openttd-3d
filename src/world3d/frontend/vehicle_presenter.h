/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file vehicle_presenter.h Vehicles and disasters drawn with approved catalog models, and their smoke. */
#ifndef WORLD3D_FRONTEND_VEHICLE_PRESENTER_H
#define WORLD3D_FRONTEND_VEHICLE_PRESENTER_H
#include "../content/catalog_pack.h"
#include "../scene/render_transform.h"
#include "../snapshot/snapshot_builder.h"
#include <optional>
#include <vector>
namespace World3D::Frontend {
/** One mesh serves every vehicle of a type; only its place, direction and colour differ. */
struct VehicleModel {
	RenderObjectKey key;
	const Content::CatalogModel *model=nullptr;
	uint8_t palette=0; ///< As CatalogArt: 1 to 16 is the company colour.
	std::shared_ptr<const Scene::MeshDescriptor> volume; ///< Smoke and fire instead of a model.
	bool clickable=true; ///< Smoke, rotors, shadows and disasters are only looked at, as in the original game.
	Scene::RenderTransform transform;
	uint32_t x=0,y=0;
};
/** Hidden vehicles and engines from outside the base set are left out. */
std::optional<std::vector<VehicleModel>> BuildCatalogVehicles(const Snapshot::WorldSnapshot &,const Content::CatalogPack &);
}
#endif
