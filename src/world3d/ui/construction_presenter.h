/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_UI_CONSTRUCTION_PRESENTER_H
#define WORLD3D_UI_CONSTRUCTION_PRESENTER_H
#include "../frontend/construction_commands.h"
#include "../frontend/world_input.h"
#include "hover_presenter.h"
#include "../backend/backend.h"
namespace World3D::UI {
struct ConstructionPreview {
	Frontend::ConstructionIntent intent;
	Frontend::ConstructionResult query;
	Frontend::SceneStamp stamp;
	std::vector<Picking::PickTile> affected;
	std::vector<std::string> lines;
	std::optional<Scene::MeshDescriptor> geometry;
	std::vector<Picking::PickTile> coverage;
};
/** Query/copy on original owner under game lock. Returned preview owns all data. */
class NativeConstructionPresenter {
public:
	Backend::Result<ConstructionPreview> Query(const Frontend::ConstructionIntent &, Frontend::SceneStamp,
		std::span<const Frontend::PresentedPickTriangle>) const;
private:
	Frontend::ConstructionCommands commands;
	const std::thread::id owner = std::this_thread::get_id();
};
/** Extruded native glyphs and volume panel; decorations do not capture input. */
Backend::Status AppendConstructionPanel(UiScene &, const Content::VoxelPack &, const ConstructionPreview &,
	std::span<const TextRun>, uint8_t scale = 1, float minimum_top = 64);
/** World-camera prism, never a fixed-camera HUD object or pick candidate. */
class ConstructionOverlay {
public:
	explicit ConstructionOverlay(Backend::IRenderBackend &backend) : backend(backend) {}
	~ConstructionOverlay() { this->Clear(); }
	Backend::Status Replace(const ConstructionPreview &);
	Backend::Status Clear();
private:
	Backend::IRenderBackend &backend;
	Backend::MeshHandle mesh;
	Backend::MaterialHandle material;
	Backend::ObjectHandle object;
};
}
#endif
