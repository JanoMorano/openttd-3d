/* OpenTTD-3D, GNU GPL version 2. Native facility state, no physical input. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/ui/views/facility_info.h"
#include "world3d_v2_info_fixture.h"
#include "world3d_v2_facility_lifecycle_sites.h"
#include "world3d_v2_water_air_sites.h"
#include "../world3d/picking/inspection_proxy_scene.h"
#include "../world3d/backend/null_backend.h"
#include "../depot_base.h"
#include "../depot_func.h"
#include "../linkgraph/linkgraph.h"
#include "../station_base.h"
#include "../industry.h"
#include "../company_base.h"
#include "../core/random_func.hpp"
#include <map>
#include <thread>
#include <filesystem>
#include <fstream>
using namespace World3D;
namespace {
template<typename Reader> auto LifecycleArt(const char *name,Reader reader) {
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/facilities"/name);REQUIRE(file);
	const std::string bytes{std::istreambuf_iterator<char>(file),{}};const auto result=reader(bytes);REQUIRE(result);return result.Value();
}
auto LifecycleScene(Backend::NullRenderBackend &backend) {
	return Picking::InspectionProxyScene(backend,false,LifecycleArt("rail.vox.json",Frontend::ReadRailFacilityAppearance),LifecycleArt("road.vox.json",Frontend::ReadRoadFacilityAppearance),LifecycleArt("water-air.vox.json",Frontend::ReadWaterAirFacilityAppearance));
}
void CheckNativeFacilityInfo(const Station &station,const UI::FacilityInfo &info) {
	CHECK(info.native_id==station.index.base());CHECK(info.owner==station.owner.base());CHECK(info.facilities==station.facilities.base());
	std::vector<Picking::PickTile> covered;
	for(auto tile:Map::Iterate())if(station.catchment_tiles.Contains(tile))covered.push_back({TileX(tile),TileY(tile)});
	CHECK(info.catchment==covered);
	std::vector<UI::InfoIndustryLink> industries;for(const auto &entry:station.industries_near)industries.push_back({entry.industry->index.base(),entry.distance});CHECK(info.industries==industries);
	REQUIRE(info.cargo.size()==NUM_CARGO);
	for(uint8_t c=0;c<NUM_CARGO;++c) {
		const auto &actual=info.cargo[c];const auto &goods=station.goods[c];CAPTURE(c);
		CHECK(actual.type==c);CHECK(actual.amount==goods.TotalCount());CHECK(actual.status==goods.status.base());CHECK(actual.rating==goods.rating);CHECK(actual.link_graph==goods.link_graph.base());CHECK(actual.node==goods.node);
		std::map<uint16_t,uint32_t> sums;
		if(goods.HasData())for(const auto &[next,packets]:*goods.GetData().cargo.Packets())for(const auto *packet:packets)sums[next.base()]+=packet->Count();
		std::vector<UI::InfoCargoLink> links;for(const auto &[station,amount]:sums)links.push_back({station,amount});CHECK(actual.next_hops==links);
	}
}
}
TEST_CASE("W43-006 copied native catchment cargo links and ratings are owned and live", "[.world3d-ni]") {
	InfoFixture fixture;UI::NativeInfoQueries queries;REQUIRE(Company::GetNumItems());auto *owner=*Company::Iterate().begin();AutoRestoreBackup company(_current_company,owner->index),local(_local_company,owner->index);
	const auto sites=TestFixture::CreateNativeLifecycleSites();REQUIRE(sites.size()==9);auto *station=Station::GetByTile(sites.front().tile);REQUIRE(station);
	station->RecomputeCatchment();auto &goods=station->goods[0];goods.GetOrCreateData().cargo.Truncate();goods.status.Set(GoodsEntry::State::Acceptance);goods.rating=173;
	REQUIRE(CargoPacket::CanAllocateItem());goods.GetOrCreateData().cargo.Append(CargoPacket::Create(station->index,uint16_t{17},Source{Source::Invalid,SourceType::Industry}),station->index);
	REQUIRE(CargoPacket::CanAllocateItem());goods.GetOrCreateData().cargo.Append(CargoPacket::Create(station->index,uint16_t{29},Source{Source::Invalid,SourceType::Industry}),StationID::Invalid());
	REQUIRE(LinkGraph::CanAllocateItem());auto *graph=LinkGraph::Create(CargoType{0});goods.link_graph=graph->index;goods.node=graph->AddNode(station);
	const auto root=Snapshot::PublishAfterGameTick();REQUIRE(root);const auto key=Snapshot::CurrentSourceKey(RenderObjectCategory::Station,station->index.base());
	const auto map=InfoMapBytes();const auto random=_random;const auto money=Company::Get(station->owner)->money;
	const auto info=UI::ReadFacilityInfo(queries,key,root->world_epoch);REQUIRE(info);CheckNativeFacilityInfo(*station,*info);REQUIRE_FALSE(info->catchment.empty());CHECK(info->cargo[0].amount==46);
	CHECK(info->cargo[0].next_hops==std::vector<UI::InfoCargoLink>{{station->index.base(),17},{StationID::Invalid().base(),29}});CHECK(info->cargo[0].link_graph!=LinkGraphID::Invalid().base());CHECK(info->cargo[0].node!=INVALID_NODE);
	const auto saved_cargo=info->cargo;const auto saved_catchment=info->catchment;
	goods.GetOrCreateData().cargo.Truncate();goods.rating=41;goods.status.Reset(GoodsEntry::State::Acceptance);
	const auto changed=UI::ReadFacilityInfo(queries,key,root->world_epoch);REQUIRE(changed);CheckNativeFacilityInfo(*station,*changed);CHECK(changed->cargo[0].amount==0);CHECK(changed->cargo[0].rating==41);CHECK(changed->cargo[0].next_hops.empty());
	CHECK(info->cargo==saved_cargo);CHECK(info->catchment==saved_catchment);CHECK(InfoMapBytes()==map);CHECK(Company::Get(station->owner)->money==money);CHECK(_random.state[0]==random.state[0]);CHECK(_random.state[1]==random.state[1]);
	auto stale=key;++stale.generation;CHECK_FALSE(UI::ReadFacilityInfo(queries,stale,root->world_epoch));CHECK_FALSE(UI::ReadFacilityInfo(queries,key,root->world_epoch+1));
	std::optional<UI::FacilityInfo> foreign;std::thread other([&]{foreign=UI::ReadFacilityInfo(queries,key,root->world_epoch);});other.join();CHECK_FALSE(foreign);
}
TEST_CASE("W43-006 neutral oilrig catchment links copy actual industry identity", "[.world3d-ni]") {
	InfoFixture fixture;REQUIRE(Company::GetNumItems());auto *owner=*Company::Iterate().begin();AutoRestoreBackup company(_current_company,owner->index),local(_local_company,owner->index);
	const auto sites=TestFixture::CreateNativeWaterSites();const auto &oilrig=sites.back();REQUIRE(std::string_view(oilrig.name)=="oilrig");auto *station=Station::GetByTile(oilrig.tile);REQUIRE(station);REQUIRE(station->industry);
	AutoRestoreBackup neutral(_settings_game.station.serve_neutral_industries,false);station->RecomputeCatchment();
	const auto root=Snapshot::PublishAfterGameTick();REQUIRE(root);UI::NativeInfoQueries queries;const auto map=InfoMapBytes();const auto random=_random;
	const auto info=UI::ReadFacilityInfo(queries,oilrig.key,root->world_epoch);REQUIRE(info);CheckNativeFacilityInfo(*station,*info);REQUIRE(info->industries.size()==1);CHECK(info->industries.front().industry==station->industry->index.base());CHECK(info->industries.front().distance==0);CHECK(InfoMapBytes()==map);CHECK(_random.state[0]==random.state[0]);CHECK(_random.state[1]==random.state[1]);
}
TEST_CASE("W43-006 native nine-family build remove and depot reincarnation retire exact scene roots", "[.world3d-ni]") {
	InfoFixture fixture;REQUIRE(Company::GetNumItems());auto *owner=*Company::Iterate().begin();AutoRestoreBackup company(_current_company,owner->index),local(_local_company,owner->index);AutoRestoreBackup funds(owner->money,Money{1'000'000'000});
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));auto scene=LifecycleScene(backend);auto root=Snapshot::LatestTickSnapshot();REQUIRE(scene.Update(root,false));const auto baseline=scene.View().size();
	const auto sites=TestFixture::CreateNativeLifecycleSites();REQUIRE(sites.size()==9);root=Snapshot::PublishAfterGameTick();REQUIRE(root);REQUIRE(scene.Update(root,false));CHECK(scene.View().size()==baseline+9);
	UI::NativeInfoQueries queries;std::map<RenderObjectKey,UI::FacilityInfo> depot_info;
	const auto original_views=scene.View();
	for(const auto &site:sites) {
		CAPTURE(site.name);const auto view=std::ranges::find_if(original_views,[&](const auto &v){return v.actor.key==site.key;});REQUIRE(view!=original_views.end());REQUIRE(view->actor.geometry);CHECK(Scene::ValidateMeshDescriptor(*view->actor.geometry));
		if(IsDepotTile(site.tile)){const auto info=UI::ReadFacilityInfo(queries,site.key,root->world_epoch);REQUIRE(info);CHECK(info->kind==UI::FacilityKind::Depot);CHECK(info->cargo.empty());CHECK(info->catchment.empty());CHECK(info->industries.empty());depot_info.emplace(site.key,*info);}
	}
	// Cargo-only refresh must neither remesh nor replace the existing station object.
	auto *station=Station::GetByTile(sites.front().tile);REQUIRE(station);++station->goods[0].rating;CHECK_FALSE(Snapshot::PublishAfterGameTick());const auto data_root=Snapshot::LatestTickSnapshot();REQUIRE(data_root);CHECK(data_root==root);REQUIRE(scene.Update(data_root,false));const auto refreshed=scene.View();REQUIRE(refreshed.size()==original_views.size());
	for(size_t i=0;i<refreshed.size();++i){CHECK(refreshed[i].object==original_views[i].object);CHECK(refreshed[i].actor.geometry==original_views[i].actor.geometry);}
	std::set<RenderObjectKey> removed;
	for(const auto &site:sites) {
		CAPTURE(site.name);REQUIRE(Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute,site.tile).Succeeded());removed.insert(site.key);const auto next=Snapshot::PublishAfterGameTick();REQUIRE(next);REQUIRE(scene.Update(next,false));const auto views=scene.View();CHECK(views.size()==baseline+9-removed.size());
		for(const auto &key:removed){CHECK(std::ranges::none_of(views,[&](const auto &view){return view.actor.key==key;}));CHECK_FALSE(UI::ReadFacilityInfo(queries,key,next->world_epoch));}
		CHECK(backend.Meshes()->LiveCount()==views.size());CHECK(backend.Objects()->LiveCount()==views.size());CHECK(backend.Materials()->LiveCount()==views.size());
	}
	// Old immutable publications still own all nine removed models.
	const auto old_rail=Frontend::BuildVoxelRailFacilities(*root,LifecycleArt("rail.vox.json",Frontend::ReadRailFacilityAppearance));REQUIRE(old_rail);CHECK(std::ranges::any_of(*old_rail,[&](const auto &model){return model.key==sites.front().key;}));
	for(const auto &site:sites)if(depot_info.contains(site.key)) {
		CAPTURE(site.name);REQUIRE(TestFixture::BuildLifecycleFacility(site.kind,DoCommandFlag::Execute,site.tile).Succeeded());const auto next=Snapshot::PublishAfterGameTick();REQUIRE(next);REQUIRE(scene.Update(next,false));const auto replacement=UI::ReadFacilityInfo(queries,site.key,next->world_epoch);REQUIRE(replacement);CHECK(replacement->lifetime!=depot_info.at(site.key).lifetime);CHECK(scene.View().size()==baseline+1);
		REQUIRE(Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute,site.tile).Succeeded());REQUIRE(scene.Update(Snapshot::PublishAfterGameTick(),false));CHECK(scene.View().size()==baseline);
	}
	REQUIRE(scene.Clear());CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);
	const auto old_epoch=root->world_epoch;{InfoFixture reloaded;const auto fresh=Snapshot::LatestTickSnapshot();REQUIRE(fresh);CHECK(fresh->world_epoch!=old_epoch);CHECK_FALSE(UI::ReadFacilityInfo(queries,sites.front().key,old_epoch));}
}
TEST_CASE("W43-006 partial joined removal keeps rail identity and shrinks owned geometry", "[.world3d-ni]") {
	InfoFixture fixture;REQUIRE(Company::GetNumItems());auto *owner=*Company::Iterate().begin();AutoRestoreBackup company(_current_company,owner->index),local(_local_company,owner->index);AutoRestoreBackup funds(owner->money,Money{1'000'000'000});
	const auto sites=TestFixture::CreateNativeLifecycleSites();const auto rail=sites.front().tile;const auto id=GetStationIndex(rail);TileIndex bus=INVALID_TILE;
	for(int y=-4;y<=4 && bus==INVALID_TILE;++y)for(int x=-4;x<=4;++x){const auto tile=rail+TileDiffXY(x,y);if(Command<Commands::BuildRoadStop>::Do({},tile,1,1,RoadStopType::Bus,false,DiagDirection::NW,ROADTYPE_ROAD,ROADSTOP_CLASS_DFLT,0,id,true).Succeeded()){bus=tile;break;}}REQUIRE(bus!=INVALID_TILE);
	REQUIRE(Command<Commands::BuildRoadStop>::Do(DoCommandFlag::Execute,bus,1,1,RoadStopType::Bus,false,DiagDirection::NW,ROADTYPE_ROAD,ROADSTOP_CLASS_DFLT,0,id,true).Succeeded());REQUIRE(GetStationIndex(bus)==id);
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));auto scene=LifecycleScene(backend);auto root=Snapshot::PublishAfterGameTick();REQUIRE(root);REQUIRE(scene.Update(root,false));const auto views=scene.View();const auto found=std::ranges::find_if(views,[&](const auto &v){return v.actor.key==sites.front().key;});REQUIRE(found!=views.end());const auto geometry=found->actor.geometry;REQUIRE(geometry);
	UI::NativeInfoQueries queries;const auto info=UI::ReadFacilityInfo(queries,sites.front().key,root->world_epoch);REQUIRE(info);const auto before_catchment=info->catchment;
	REQUIRE(Command<Commands::RemoveRoadStop>::Do(DoCommandFlag::Execute,bus,1,1,RoadStopType::Bus,true).Succeeded());root=Snapshot::PublishAfterGameTick();REQUIRE(root);REQUIRE(scene.Update(root,false));const auto partial=scene.View();const auto remaining=std::ranges::find_if(partial,[&](const auto &v){return v.actor.key==sites.front().key;});REQUIRE(remaining!=partial.end());REQUIRE(remaining->actor.geometry);CHECK(remaining->actor.geometry->indices.size()<geometry->indices.size());CHECK(std::ranges::count_if(partial,[&](const auto &v){return v.actor.key==sites.front().key;})==1);
	const auto changed=UI::ReadFacilityInfo(queries,sites.front().key,root->world_epoch);REQUIRE(changed);CHECK(changed->key==info->key);CHECK(changed->facilities!=info->facilities);CheckNativeFacilityInfo(*Station::Get(id),*changed);CHECK(info->catchment==before_catchment);
	REQUIRE(Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute,rail).Succeeded());root=Snapshot::PublishAfterGameTick();REQUIRE(root);REQUIRE(scene.Update(root,false));CHECK_FALSE(UI::ReadFacilityInfo(queries,sites.front().key,root->world_epoch));CHECK(std::ranges::none_of(scene.View(),[&](const auto &v){return v.actor.key==sites.front().key;}));REQUIRE(scene.Clear());CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);
}
