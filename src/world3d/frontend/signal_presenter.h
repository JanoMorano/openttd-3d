/* OpenTTD-3D, GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_SIGNAL_PRESENTER_H
#define WORLD3D_FRONTEND_SIGNAL_PRESENTER_H
#include "../backend/backend.h"
#include "../backend/instance_resources.h"
#include "../snapshot/snapshot_builder.h"
#include "catalog_presenter.h"
#include <map>
namespace World3D::Frontend {
using DevicePalette=std::array<std::array<float,4>,16>;
struct SignalPart {
	RenderObjectKey key;
	uint16_t slot=0;
	Scene::InstanceDescriptor instance;
	const Content::CatalogModel *model=nullptr; ///< Missing means a plain box.
};
/** Owned solid parts; time only animates native aspects, never simulation. Catalog signals replace the boxes; catalog crossings carry their own lamps. */
std::optional<std::vector<SignalPart>> BuildVoxelDevices(const Snapshot::WorldSnapshot &,const DevicePalette &,uint64_t milliseconds,const Content::CatalogPack *catalog=nullptr);
class SignalPresenter {
	Backend::IRenderBackend &backend;
	Backend::RenderThreadGuard thread;
	Backend::MeshHandle mesh;
	Backend::MaterialHandle material;
	Scene::MeshDescriptor geometry;
	const std::shared_ptr<const CatalogArt> catalog;
	std::map<const Content::CatalogModel *,Backend::MeshHandle> models;
	Backend::MaterialHandle picture;
	struct Shown {Backend::InstanceHandle handle;const Content::CatalogModel *model;};
	std::map<std::pair<RenderObjectKey,uint16_t>,Shown> handles;
	std::vector<SignalPart> parts;
	/** Catalog signals of one map chunk and the domains they were built from; an untouched chunk is not built again. */
	struct ChunkParts {std::shared_ptr<const void> terrain,infrastructure,devices;std::vector<SignalPart> parts;bool blinking=false,shown=false;};
	std::map<Snapshot::ChunkAddress,ChunkParts> built;
	uint64_t epoch=0,revision=0;
	std::shared_ptr<const Snapshot::ChunkDomainsMap> chunks;
	std::shared_ptr<const Snapshot::PresentationState> presentation;
	DevicePalette palette{};
	uint32_t width=0,height=0;
	uint64_t builds=0;
	bool blinking=false,blink_phase=false;
public:
	explicit SignalPresenter(Backend::IRenderBackend &backend,std::shared_ptr<const CatalogArt> catalog={}):backend(backend),catalog(std::move(catalog)) {this->thread.Claim();}
	~SignalPresenter(){this->Clear();}
	Backend::Status Update(const Snapshot::WorldSnapshot &,const DevicePalette &,uint64_t milliseconds);
	Backend::Status Clear();
	Backend::MeshHandle Mesh() const{return this->mesh;}
	const Scene::MeshDescriptor &Geometry() const{return this->geometry;}
	const std::vector<SignalPart> &View() const{return this->parts;}
	/** Material of the catalog signals, once one is shown. */
	Backend::MaterialHandle Picture() const{return this->picture;}
	uint64_t BuildCount() const{return this->builds;}
};
}
#endif
