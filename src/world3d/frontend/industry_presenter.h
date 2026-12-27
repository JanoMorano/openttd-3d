/* OpenTTD-3D, GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_INDUSTRY_PRESENTER_H
#define WORLD3D_FRONTEND_INDUSTRY_PRESENTER_H
#include "facility_geometry.h"
#include "geometry_detail.h"
#include "../snapshot/snapshot_builder.h"
#include "../backend/result.h"
namespace World3D::Frontend {
enum class IndustryModule : uint8_t {Yard,Pit,Headframe,Boiler,Transformer,Shed,Logs,Trees,Tank,Pump,Barn,Silo,Mill,Office,Processing,WaterTank,CandyTrees,SweetFactory,Batteries,ColaWell,ToyShop,ToyFactory,PlasticFountain,FizzyFactory,BubbleGenerator,ToffeeQuarry,SugarMine,Crane,Conveyor};
struct IndustryDraw {uint8_t x=0,z=0,width=0,length=0,height=0,procedure=0;uint16_t ground_sprite=0,building_sprite=0;bool ground_recolour=false,building_recolour=false;};
struct IndustryTileArt {IndustryModule module=IndustryModule::Yard;bool animated=false;std::string family;std::array<IndustryDraw,4> draws;};
struct IndustryAppearance {
	std::array<std::array<uint8_t,4>,32> colours{};std::array<IndustryTileArt,175> tiles;
	std::array<std::array<int16_t,4>,96> sugar{};std::array<std::array<int16_t,4>,50> toys{};
	std::array<uint8_t,70> toffee{};std::array<uint8_t,40> bubbles{};
	std::array<std::array<uint8_t,2>,5> piles{};std::array<std::array<uint8_t,2>,6> sparks{};
};
bool IsVoxelIndustry(const Snapshot::StructureRecord &);
Backend::Result<IndustryAppearance> ReadIndustryAppearance(std::string_view);
std::optional<std::vector<FacilityModel>> BuildVoxelIndustries(const Snapshot::WorldSnapshot &,const IndustryAppearance &,const GeometryView &view={});
/** Reuse validated whole-industry bounds while immutable input and LODs agree. */
class IndustryComponentCache {
	const IndustryAppearance appearance;
	std::shared_ptr<const Snapshot::WorldSnapshot> source;
	using Bounds=std::map<RenderObjectKey,std::optional<Bounds3>>;
	struct Entry {std::array<std::optional<Bounds>,3> lods;};
	std::map<Snapshot::ChunkAddress,Entry> entries;
public:
	explicit IndustryComponentCache(IndustryAppearance appearance):appearance(std::move(appearance)) {}
	std::optional<std::vector<FacilityModel>> Prepare(const std::shared_ptr<const Snapshot::WorldSnapshot> &,const GeometryView &);
	void Clear() {this->entries.clear();this->source.reset();}
};
}
#endif
