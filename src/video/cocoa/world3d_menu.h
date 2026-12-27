/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_COCOA_MENU_H
#define WORLD3D_COCOA_MENU_H
#include "../../world3d/ui/menu_dialogs.h"
#include "../../world3d/frontend/placement.h"
#include "../../world3d/frontend/construction_commands.h"
class World3DFrontend;
namespace World3D::Landscape { struct LandscapeSceneStats; }
namespace World3D::Frontend { class FrontendLifecycle; }
/** Native owner of copied menu values and GPU resources on the existing render thread. */
class World3DMenu {
public:
	explicit World3DMenu(World3DFrontend &);
	~World3DMenu();
	bool Start(const char *executable, std::string &error);
	bool Prepare(std::string &error);
	bool Presented(World3D::Frontend::SceneStamp, std::string &error);
	bool Input(const World3D::UI::UiInputEvent &, std::string &error);
	bool ReleaseResources(std::string &error);
	void SynchronizeInput();
	void CancelNavigation();
	void RendererFailed(World3D::Frontend::FrontendLifecycle &);
	World3D::Landscape::LandscapeSceneStats WorldStatistics() const;
	World3D::Frontend::PlacementTool LandscapeTool() const;
	uint64_t ConstructionCommits() const;
	std::optional<World3D::Frontend::ConstructionResult> LastConstruction() const;
	std::optional<World3D::Frontend::ConstructionResult> ConstructionEstimate() const;
	std::optional<World3D::Picking::PickTile> ConstructionTarget() const;
	uint64_t DisplayedTerrainHash(World3D::Picking::PickTile) const;
	uint64_t DisplayedGeometryHash(World3D::Picking::PickTile) const;
	std::shared_ptr<const World3D::UI::UiScene> Scene() const;
	World3D::UI::DialogPage Page() const;
	World3D::Frontend::Phase CurrentPhase() const;
	std::optional<World3D::Frontend::GeneratedWorld> AcceptedWorld() const;
	std::optional<World3D::UI::UiView> WorldView() const;
	StringID Notice() const;
	const World3D::UI::PresentationSettings &Settings() const;
private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};
#endif
