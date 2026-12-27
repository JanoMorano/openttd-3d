/* OpenTTD-3D, GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_SCENERY_PRESENTER_H
#define WORLD3D_FRONTEND_SCENERY_PRESENTER_H
#include "facility_geometry.h"
#include "geometry_detail.h"
#include "../backend/result.h"
#include "../snapshot/snapshot_builder.h"
#include <string_view>
namespace World3D::Frontend {
struct SceneryAppearance {
	std::array<std::array<uint8_t,4>,16> colours{};
	std::array<uint16_t,9> fields{};
	std::array<uint16_t,7> fences{};
	std::array<uint16_t,8> rough{};
	std::array<uint16_t,2> rocks{};
	std::array<std::array<float,3>,4> climate_tints{};
};
Backend::Result<SceneryAppearance> ReadSceneryAppearance(std::string_view);
std::optional<std::vector<FacilityModel>> BuildVoxelScenery(const Snapshot::WorldSnapshot &,const SceneryAppearance &,const GeometryView &view={});
struct SceneryIndexRange {uint32_t first_index=0,index_count=0;};
struct SceneryModel {
	FacilityModel aggregate;
	Vec3 origin; ///< Tile x/z and native base height,independent of body/fence bounds.
	std::array<SceneryIndexRange,5> parts{}; ///< Body,NE,SE,SW,NW; empty edges have zero count.
};
std::optional<std::vector<SceneryModel>> BuildVoxelSceneryComponents(const Snapshot::WorldSnapshot &,const SceneryAppearance &,const GeometryView &view={});
/** Immutable CPU scenery receipts for the current chunk selection. */
class SceneryComponentCache {
	const SceneryAppearance appearance;
	struct Entry {
		Snapshot::ImmutableRecords<Snapshot::TerrainRecord> terrain;
		std::array<std::shared_ptr<const std::vector<SceneryModel>>,3> models;
	};
	std::map<Snapshot::ChunkAddress,Entry> entries;
	uint64_t epoch=0;
	uint32_t width=0,height=0;
	uint8_t climate=0,quality=0;
public:
	using Prepared = std::map<Snapshot::ChunkAddress,std::shared_ptr<const std::vector<SceneryModel>>>;
	explicit SceneryComponentCache(SceneryAppearance appearance):appearance(std::move(appearance)) {}
	std::optional<Prepared> Prepare(const Snapshot::WorldSnapshot &,const GeometryView &);
	void Clear() {this->entries.clear();this->epoch=0;}
};
}
#endif
