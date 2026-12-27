/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_WORLD_PRESENTER_H
#define WORLD3D_FRONTEND_WORLD_PRESENTER_H
#include "contracts.h"
#include "world_input.h"
#include "../landscape/landscape_scene.h"
namespace World3D::Frontend {
/** Render-owner consumer of a completed session value; never reads the live map. */
class WorldPresenter {
public:
	explicit WorldPresenter(Backend::IRenderBackend &backend, Landscape::TerrainPainter paint = {}, std::optional<Landscape::WaterPainter> water = {}, std::optional<Landscape::VegetationPainter> vegetation = {}, std::optional<Landscape::RoadPainter> roads = {}) : backend(backend), paint(std::move(paint)), water(std::move(water)), vegetation(std::move(vegetation)), roads(std::move(roads)) { this->thread.Claim(); }
	~WorldPresenter();
	Backend::Status Present(const GeneratedWorld &, const CameraFrame &);
	Backend::Status Refresh(std::shared_ptr<const Snapshot::WorldSnapshot>, const CameraFrame &);
	Backend::Status Clear();
	Landscape::LandscapeSceneStats Statistics() const;
	std::shared_ptr<const std::vector<PresentedPickTriangle>> PickGeometry();
	Backend::Status SetHover(const std::optional<Picking::HoverRenderItem> &hover) { return this->scene ? this->scene->SetHover(hover) : Backend::Status::Ok(); }
	GenerationTicket Ticket() const { return this->ticket; }
	uint64_t Epoch() const { return this->epoch; }
private:
	Backend::IRenderBackend &backend;
	Landscape::TerrainPainter paint;
	std::optional<Landscape::WaterPainter> water;
	std::optional<Landscape::VegetationPainter> vegetation;
	std::optional<Landscape::RoadPainter> roads;
	Backend::RenderThreadGuard thread;
	std::unique_ptr<Landscape::LandscapeScene> scene;
	std::shared_ptr<const Snapshot::WorldSnapshot> root;
	GenerationTicket ticket = 0;
	uint64_t epoch = 0, surface_generation = 0;
	std::vector<Landscape::LandscapeBatchView> pick_views;
	std::shared_ptr<const std::vector<PresentedPickTriangle>> pick_geometry;
};
}
#endif
