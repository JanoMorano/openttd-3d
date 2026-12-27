/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file effect_volume.h Smoke, steam, sparks and explosions as volumes that can be seen through. */
#ifndef WORLD3D_FRONTEND_EFFECT_VOLUME_H
#define WORLD3D_FRONTEND_EFFECT_VOLUME_H
#include "../scene/mesh_descriptor.h"
#include "../snapshot/schema.h"
#include <memory>
#include <optional>
namespace World3D::Frontend {
/** One moment of an effect; its middle is where the game puts the effect. */
struct EffectVolume {
	std::shared_ptr<const Scene::MeshDescriptor> mesh; ///< Shared by every effect in the same moment, for as long as the program runs.
	Vec3 shift{}; ///< Rise and drift since the effect appeared.
	float turn=0; ///< About the vertical axis, so that neighbours do not look alike.
};
/** A cloud of the sky about ten tiles long around its middle, one of six, made of flat faces. */
std::shared_ptr<const Scene::MeshDescriptor> BuildSkyCloud(unsigned shape);
/** Nothing for the bulldozer and the bubble, which are solid catalog models. The picture coordinate must be a white one; the vertices carry the colours. */
std::optional<EffectVolume> BuildEffectVolume(const Snapshot::EffectRecord &,std::array<float,2> white);
}
#endif
