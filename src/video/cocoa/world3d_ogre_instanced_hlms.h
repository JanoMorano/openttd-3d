/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_OGRE_INSTANCED_HLMS_H
#define WORLD3D_OGRE_INSTANCED_HLMS_H
#include "OgreHlmsPbs.h"
#include "../../world3d/scene/instance_batch.h"
/** PBS specialization keeps shared material state separate from the instance stream. */
class World3DOgreInstancedHlms final : public Ogre::HlmsPbs {
public:
	World3DOgreInstancedHlms(Ogre::Archive *, Ogre::ArchiveVec *);
	~World3DOgreInstancedHlms() override;
	struct Batch;
	Batch *CreateBatch(const std::vector<World3D::Scene::PackedInstance> &);
	void DestroyBatch(Batch *);
	/** Frees the shared upload buffers; call before the root and its memory manager go away. */
	void ReleaseStreams();
	void Bind(Ogre::Renderable *, Batch *, size_t index);
	void Unbind(Ogre::Renderable *);
	/** What the sky does to a material. */
	struct Sky { bool cloud=false, shadow=false, shine=false; };
	void SetSky(const Ogre::HlmsDatablock *, Sky);
	/** Shadow map of the sun and mirror image of the world, both drawn before the picture of the player. */
	struct Surroundings {
		const Ogre::Camera *sun = nullptr, *mirror = nullptr; ///< The passes that draw them.
		Ogre::TextureGpu *shadow = nullptr, *image = nullptr; ///< Nothing when switched off.
		std::array<float,12> sun_rows{}; ///< World to place and depth in the shadow map.
		std::array<float,16> screen{}; ///< World to the picture of the player.
		float texel = 0; ///< One texel of the shadow map on the ground.
		float level = 0; ///< Height of the mirroring water.
		bool soft = false; ///< Smoother edges of the shadows.
	};
	void SetSurroundings(const Surroundings &);
	void BindIndexedMaterial(const Ogre::HlmsDatablock *, Ogre::TextureGpu *, Ogre::TextureGpu *);
	void UnbindIndexedMaterial(const Ogre::HlmsDatablock *);
	Ogre::uint32 fillBuffersForV2(const Ogre::HlmsCache *, const Ogre::QueuedRenderable &, bool caster, Ogre::uint32 last_hash, Ogre::CommandBuffer *) override;
	void preCommandBufferExecution(Ogre::CommandBuffer *) override;
	void frameEnded() override;
protected:
	void calculateHashForPreCreate(Ogre::Renderable *, Ogre::PiecesMap *) override;
	void calculateHashForPreCaster(Ogre::Renderable *, Ogre::PiecesMap *, const Ogre::PiecesMap *) override;
private:
	struct Impl;
	std::unique_ptr<Impl> impl;
	void Pieces(Ogre::Renderable *, Ogre::PiecesMap *);
	void BindIndexedTextures(Ogre::Renderable *, Ogre::CommandBuffer *);
};
#endif /* WORLD3D_OGRE_INSTANCED_HLMS_H */
