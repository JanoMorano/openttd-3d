/* OpenTTD-3D, GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_TOWN_PRESENTER_H
#define WORLD3D_FRONTEND_TOWN_PRESENTER_H
#include "facility_geometry.h"
#include "geometry_detail.h"
#include "../snapshot/snapshot_builder.h"
#include "../backend/result.h"
namespace World3D::Frontend {
enum class TownFamily : uint8_t {TallOffice,Office,SmallFlats,Church,LargeOffice,TownHouses,Hotel,Statue,Fountain,Park,ShopsOffices,ModernOffice,Warehouse,Stadium,OldHouses,Cottages,Houses,Flats,Theater,Offices,Cinema,ShoppingMall,Igloo,Tepees,Teapot,PiggyBank};
struct TownDrawBox {uint8_t x=0,z=0,width=0,length=0,height=0,colour=0;uint16_t sprite=0;bool bare=true;};
struct TownHouseArt {
	uint8_t root=0,part_x=0,part_y=0,width=0,length=0,climates=0,wall=0,roof=0;
	TownFamily family=TownFamily::TallOffice;
	std::array<TownDrawBox,16> draws{};
};
struct TownAppearance {std::array<std::array<uint8_t,4>,32> colours{};std::array<TownHouseArt,110> houses{};};
bool IsVoxelTown(const Snapshot::StructureRecord &);
Backend::Result<TownAppearance> ReadTownAppearance(std::string_view);
std::optional<std::vector<FacilityModel>> BuildVoxelTowns(const Snapshot::WorldSnapshot &,const TownAppearance &,const GeometryView &view={});
/** Validated chunk bounds for one immutable source; no offscreen meshes are retained. */
class TownComponentCache {
	const TownAppearance appearance;
	struct Entry {Bounds3 bounds;uint8_t validated_lods=0;};
	std::map<Snapshot::ChunkAddress,Entry> entries;
	std::shared_ptr<const Snapshot::WorldSnapshot> source;
public:
	explicit TownComponentCache(TownAppearance appearance):appearance(std::move(appearance)) {}
	std::optional<std::vector<FacilityModel>> Prepare(const std::shared_ptr<const Snapshot::WorldSnapshot> &,const GeometryView &);
	void Clear() {this->entries.clear();this->source.reset();}
};
}
#endif
