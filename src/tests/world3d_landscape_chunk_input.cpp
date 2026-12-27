/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/chunk_input.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../clear_map.h"
#include "../void_map.h"
#include "../timer/timer_game_tick.h"
#include "../core/backup_type.hpp"
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
TEST_CASE("W09-036 native frozen tick zero yields usable landscape chunks without inventing source time")
{
	AutoRestoreBackup mode(_game_mode,GameMode::Normal);AutoRestoreBackup tick(TimerGameTick::counter,TimerGameTick::TickCounter{0});
	Snapshot::StopTickSnapshotSource();Map::Allocate(512,512);
	for(auto tile:Map::Iterate()) {if(IsInnerTile(tile))MakeClear(tile,ClearGround::Grass,3);else MakeVoid(tile);SetTileHeight(tile,0);}
	const auto root=Snapshot::PublishAfterGameTick();REQUIRE(root);CHECK(root->source_revision==0);CHECK(root->revision>0);CHECK(root->world_epoch>0);REQUIRE(root->chunks->size()==1024);
	for(const auto &[key,domains]:*root->chunks) {const auto input=AssembleLandscapeChunk(root,key);CHECK(input);if(input)CHECK(input->Owner()==RenderObjectKey{RenderObjectCategory::Tile,key.y*16*512+key.x*16,root->world_epoch});}
	Snapshot::StopTickSnapshotSource();
}
namespace {
class SliceSource final : public Snapshot::WorldSource {
public:
	SliceSource() {
		const std::array kinds{Snapshot::TileClass::Clear,Snapshot::TileClass::Water,Snapshot::TileClass::Road,Snapshot::TileClass::Trees,Snapshot::TileClass::House,Snapshot::TileClass::Railway};
		for (uint32_t x=0;x<6;++x) {
			const RenderObjectKey key{RenderObjectCategory::Tile,x,17}; Snapshot::TerrainRecord tile{key,x,0}; tile.tile_class=kinds[x]; tile.water=x==1?Snapshot::WaterClass::Sea:Snapshot::WaterClass::Unknown; data.terrain.push_back(tile);
			Snapshot::InfrastructureRecord infrastructure{key,x,0}; if (x==2) infrastructure.road_bits=10; if (x==5) infrastructure.rail_bits=1; data.infrastructure.push_back(infrastructure); data.devices.push_back({key,x,0});
		}
		data.vegetation.push_back({{RenderObjectCategory::Tile,3,17},3,0,2,0,3}); data.structures.push_back({{RenderObjectCategory::House,4,9},4,0,Snapshot::StructureClass::House}); data.devices[5].signal_bits=1;
		Snapshot::VehicleRecord vehicle; vehicle.key={RenderObjectCategory::Vehicle,7,3}; vehicle.kind=Snapshot::VehicleClass::Train; entities.vehicles.push_back(vehicle);
		Snapshot::EffectRecord effect; effect.key={RenderObjectCategory::Effect,8,2}; effect.kind=Snapshot::EffectClass::SteamSmoke; entities.effects.push_back(effect);
	}
	uint32_t Width() const override { return 6; } uint32_t Height() const override { return 1; } uint64_t Revision() const override { return this->revision; }
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress) const override { return this->data; }
	Snapshot::EntitySnapshot ReadEntities() const override { return this->entities; }
	Snapshot::ChunkSnapshot data; Snapshot::EntitySnapshot entities; uint64_t revision=1;
};
}
TEST_CASE("W09-023 owns real published landscape views without projecting excluded object domains")
{
	SliceSource source; Snapshot::SnapshotBuilder builder; auto root=builder.BuildAfterTick(source,{},{},{},9); REQUIRE(root);
	const auto input=AssembleLandscapeChunk(root,{0,0}); REQUIRE(input);
	CHECK(input->Revision()==root->revision); CHECK(input->SourceRevision()==root->source_revision); CHECK(input->WorldEpoch()==9); CHECK(input->Width()==6); CHECK(input->Height()==1); CHECK(input->Key()==ChunkKey{0,0}); CHECK(input->Owner()==RenderObjectKey{RenderObjectCategory::Tile,0,17});
	CHECK(input->Terrain().data()==root->chunks->at({0,0}).terrain->data()); CHECK(input->Foundations().data()==root->chunks->at({0,0}).infrastructure->data()); CHECK(input->Vegetation().data()==root->chunks->at({0,0}).vegetation->data());
	CHECK(input->Terrain().size()==6); CHECK(std::ranges::distance(input->Water())==1); CHECK(std::ranges::distance(input->Roads())==1); CHECK(input->Vegetation().size()==1);
	CHECK(input->Water().begin()->x==1); CHECK(input->Roads().begin()->x==2); CHECK(input->Vegetation()[0].x==3); CHECK(input->Vegetation()[0].tree_count==2);
	source.data.terrain[0].base_height=8; source.data.infrastructure[2].road_bits=5; source.data.vegetation[0].tree_count=4; ++source.revision;
	const std::array changes{Snapshot::WorldDirtyEvent{Snapshot::DirtyCategory::Terrain,Snapshot::TileDirtyRectangle{0,0,6,1}},Snapshot::WorldDirtyEvent{Snapshot::DirtyCategory::Infrastructure,Snapshot::TileDirtyRectangle{0,0,6,1}},Snapshot::WorldDirtyEvent{Snapshot::DirtyCategory::Vegetation,Snapshot::TileDirtyRectangle{0,0,6,1}}};
	const auto next=builder.BuildAfterTick(source,changes,{},{},9); REQUIRE(next); const auto updated=AssembleLandscapeChunk(next,{0,0}); REQUIRE(updated);
	CHECK(updated->Revision()>input->Revision()); CHECK(updated->WorldEpoch()==input->WorldEpoch()); CHECK(updated->Terrain()[0].base_height==8); CHECK(updated->Foundations()[2].road_bits==5); CHECK(updated->Vegetation()[0].tree_count==4);
	CHECK(next->chunks->at({0,0}).structures==root->chunks->at({0,0}).structures); CHECK(next->chunks->at({0,0}).devices==root->chunks->at({0,0}).devices);
	root.reset(); source.data={}; CHECK(input->Terrain()[0].base_height==0); CHECK(input->Foundations()[2].road_bits==10); CHECK(input->Vegetation()[0].tree_count==2); CHECK(input->Owner()==updated->Owner());
}
TEST_CASE("W09-023 rejects malformed metadata and mismatched authoritative tile ownership")
{
	SliceSource source; Snapshot::SnapshotBuilder builder; const auto root=builder.BuildAfterTick(source,{},{},{},9); REQUIRE(root);
	CHECK_FALSE(AssembleLandscapeChunk({},{0,0})); CHECK_FALSE(AssembleLandscapeChunk(root,{1,0}));
	for (int kind=0;kind<8;++kind) {
		auto bad=std::make_shared<Snapshot::WorldSnapshot>(*root); auto chunks=*root->chunks; auto &d=chunks.at({0,0}); auto terrain=*d.terrain; auto infrastructure=*d.infrastructure;
		switch (kind) { case 0:bad->revision=0;break;case 1:bad->world_epoch=0;break;case 2:bad->schema_version=0;break;case 3:terrain[0].key.generation=0;break;case 4:terrain[0].key.authoritative_id=1;break;case 5:terrain.push_back(terrain[0]);break;case 6:infrastructure[0].key.generation=99;break;case 7:d.vegetation.reset();break; }
		d.terrain=std::make_shared<const std::vector<Snapshot::TerrainRecord>>(terrain); d.infrastructure=std::make_shared<const std::vector<Snapshot::InfrastructureRecord>>(infrastructure); bad->chunks=std::make_shared<const Snapshot::ChunkDomainsMap>(chunks); CAPTURE(kind); CHECK_FALSE(AssembleLandscapeChunk(bad,{0,0}));
	}
}
TEST_CASE("W09-036 source tick zero is distinct from invalid publication or world identity")
{
	SliceSource source;source.revision=0;Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},9);REQUIRE(root);
	const auto input=AssembleLandscapeChunk(root,{0,0});REQUIRE(input);CHECK(input->SourceRevision()==0);CHECK(input->Revision()==1);CHECK(input->Owner()==RenderObjectKey{RenderObjectCategory::Tile,0,17});
	for(unsigned defect=0;defect<3;++defect) {auto bad=std::make_shared<Snapshot::WorldSnapshot>(*root);if(defect==0)bad->revision=0;else if(defect==1)bad->world_epoch=0;else bad->schema_version=0;CHECK_FALSE(AssembleLandscapeChunk(bad,{0,0}));}
}
