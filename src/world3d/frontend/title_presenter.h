/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file title_presenter.h The name of the game over the world behind the main menu. It stands in the world, so it casts a shadow on it. */
#ifndef WORLD3D_FRONTEND_TITLE_PRESENTER_H
#define WORLD3D_FRONTEND_TITLE_PRESENTER_H
#include "../backend/backend.h"
#include "../backend/object_resources.h"
#include "../math/camera_matrices.h"
#include <optional>
namespace World3D::Frontend {
/** Where the name belongs on the screen; all numbers are parts of the height of the screen. */
struct TitlePlace {float middle,height,width;}; ///< Middle from the top edge, room for its height and width.
/** Nothing when the camera does not look down at the ground. */
std::optional<Scene::RenderTransform> PlaceTitle(const CameraMatrices &,TitlePlace);

class TitlePresenter {
	Backend::IRenderBackend &backend;
	Backend::MaterialHandle material;
	Backend::MeshHandle mesh;
	Backend::ObjectHandle object;
public:
	explicit TitlePresenter(Backend::IRenderBackend &backend):backend(backend) {}
	~TitlePresenter() {this->Clear();}
	Backend::Status Update(const CameraMatrices &,TitlePlace);
	void Clear();
};
}
#endif
