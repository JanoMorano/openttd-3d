/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file cloud_presenter.h Clouds over the map. They only decorate: no picking, no part in the simulation. */
#ifndef WORLD3D_FRONTEND_CLOUD_PRESENTER_H
#define WORLD3D_FRONTEND_CLOUD_PRESENTER_H
#include "../backend/backend.h"
#include "../backend/object_resources.h"
#include <array>
#include <cmath>
#include <vector>
namespace World3D::Frontend {
/** The sky is a drifting grid with at most one cloud in a cell. The shader of the ground repeats this rule for the shadows, see world3d_ogre_instanced_hlms.mm. */
struct SkyCloud {float x,z,size,turn;unsigned shape;};
constexpr float SKY_CELL=36,SKY_HEIGHT=11;
/** 32 different cells in a row: both ways the sky repeats itself after 256 cells of drift. */
inline std::array<double,2> SkyDrift(double seconds) {const double x=std::fmod(seconds*.35,SKY_CELL*256.);return {x,x*.375};}
std::vector<SkyCloud> SkyClouds(double seconds,float x,float z,float reach,float width,float height);

class CloudPresenter {
	static constexpr unsigned SHAPES=6;
	Backend::IRenderBackend &backend;
	Backend::MaterialHandle material;
	std::array<Backend::MeshHandle,SHAPES> meshes{};
	std::array<std::vector<Backend::ObjectHandle>,SHAPES> objects; ///< Reused by whichever clouds are near.
public:
	explicit CloudPresenter(Backend::IRenderBackend &backend):backend(backend) {}
	~CloudPresenter() {this->Clear();}
	Backend::Status Update(double seconds,Vec3 eye,float width,float height);
	void Clear();
};
}
#endif
