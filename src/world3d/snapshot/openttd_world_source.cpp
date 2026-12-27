/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file openttd_world_source.cpp Synchronous game-thread copies of authoritative state. */

#include "../../stdafx.h"
#include "openttd_world_source.h"
#include "conversion.h"
#include "../adapter.h"
#include "../../gfx_func.h"
#include "../../blitter/base.hpp"
#include "../../spritecache.h"
#include "../../spriteloader/sprite_file_type.hpp"
#include "../../table/sprites.h"
#include "../../bridge_map.h"
#include "../../bridge.h"
#include "../../tunnelbridge_map.h"
#include "../../clear_map.h"
#include "../../newgrf.h"
#include "../../effectvehicle_base.h"
#include "../../roadveh.h"
#include "../../train.h"
#include "../../rail_map.h"
#include "../../road_map.h"
#include "../../station_map.h"
#include "../../tree_map.h"
#include "../../water_map.h"

#include "../../safeguards.h"

namespace World3D::Snapshot {

OpenTTDWorldSource::OpenTTDWorldSource(SourceCaptureContext context, uint64_t tile_epoch) : context(std::move(context)), tile_epoch(tile_epoch), source_thread(std::this_thread::get_id()) {}
bool OpenTTDWorldSource::IsSourceThread() const { return this->source_thread == std::this_thread::get_id(); }
std::optional<GrassSpriteSource> OpenTTDWorldSource::ReadGrassSpriteSource() const
{
	if (!this->IsSourceThread()) return {};
	const auto &stamp = this->context.indexed_source_stamp;
	const auto valid = [&] {
		return this->context.indexed_source_epoch && stamp.world_epoch && stamp.graphics_epoch && stamp.graphics_ready &&
			(!stamp.source_epoch || stamp.source_epoch == this->context.indexed_source_epoch) && CurrentIndexedSourceStamp() == stamp;
	};
	if (!valid() || GetSpriteType(SPR_FLAT_GRASS_TILE) != SpriteType::Normal || GetBlitterMode(PAL_NONE) != BlitterMode::Normal) return {};
	auto *origin = GetOriginFile(SPR_FLAT_GRASS_TILE);
	if (origin == nullptr) return {};
	GrassSpriteSource result{this->context.indexed_source_epoch, stamp.graphics_epoch, SPR_FLAT_GRASS_TILE,
		GetSpriteLocalID(SPR_FLAT_GRASS_TILE), PAL_NONE, uint8_t(to_underlying(_settings_game.game_creation.landscape)),
		IndexedDrawMode::Normal, origin->GetFilename(), origin->NeedsPaletteRemap()};
	const auto &cached = this->context.cached_grass_source;
	if (cached && cached->origin_bytes) {
		result.origin_bytes = cached->origin_bytes;
		if (result == *cached && valid()) return result;
	}
	// Read the retained handle, including TAR member bounds; never reopen a name.
	const auto begin = origin->GetStartPos(), end = origin->GetEndPos();
	if (end <= begin || end - begin > 16u * 1024u * 1024u) return {};
	auto bytes = std::make_shared<std::vector<uint8_t>>(end - begin);
	const auto position = origin->GetPos();
	origin->SeekTo(begin, SEEK_SET);
	origin->ReadBlock(bytes->data(), bytes->size());
	const bool complete = origin->GetPos() == end;
	origin->SeekTo(position, SEEK_SET);
	if (!complete) return {};
	result.origin_bytes = std::move(bytes);
	if (!valid()) return {};
	return result;
}
Backend::Result<NativeGrassSource> OpenTTDWorldSource::CaptureFlatGrassSource(RenderObjectKey key) const
{
	using Backend::Error; using Backend::ErrorCategory;
	// The existing capture checks source-thread affinity, key generation and the full lifetime stamp.
	const auto palette = this->CapturePartPalette(key, 0, SPR_FLAT_GRASS_TILE, PAL_NONE, 0);
	if (!palette) return palette.GetError();
	if (key.category != RenderObjectCategory::Tile || key.authoritative_id >= Map::Size()) return Error(ErrorCategory::InvalidData,"native grass tile key rejected");
	const TileIndex tile{key.authoritative_id};
	if (!IsTileType(tile, TileType::Clear) || GetClearGround(tile) != ClearGround::Grass || GetClearDensity(tile) != 3 ||
		IsSnowTile(tile) || GetTileSlope(tile) != SLOPE_FLAT) return Error(ErrorCategory::Unsupported,"native tile does not select flat full grass");
	if (GetSpriteType(SPR_FLAT_GRASS_TILE) != SpriteType::Normal) return Error(ErrorCategory::InvalidData,"native grass sprite type rejected");
	const auto *origin = GetOriginFile(SPR_FLAT_GRASS_TILE);
	if (origin == nullptr) return Error(ErrorCategory::InvalidData,"native grass sprite origin absent");
	NativeGrassSource result{palette.Value(), SPR_FLAT_GRASS_TILE, GetSpriteLocalID(SPR_FLAT_GRASS_TILE),
		uint8_t(to_underlying(_settings_game.game_creation.landscape)), origin->GetFilename(), origin->NeedsPaletteRemap()};
	if (CurrentIndexedSourceStamp() != this->context.indexed_source_stamp) return Error(ErrorCategory::InvalidData,"native grass source changed during capture");
	return result;
}
Backend::Result<PartPaletteContext> OpenTTDWorldSource::CapturePartPalette(RenderObjectKey key,uint32_t ordinal,uint32_t image,uint32_t palette,uint64_t remap_revision) const
{
	using Backend::Error; using Backend::ErrorCategory;
	if (!this->IsSourceThread()) return Error(ErrorCategory::Internal,"native part palette requires source thread");
	const auto &stamp=this->context.indexed_source_stamp;
	const auto valid_source=[&] {
		return this->context.indexed_source_epoch && stamp.world_epoch && stamp.graphics_epoch && stamp.graphics_ready &&
			(!stamp.source_epoch || stamp.source_epoch==this->context.indexed_source_epoch) && CurrentIndexedSourceStamp()==stamp;
	};
	if (!key.IsValid() || key!=this->Key(key.category,key.authoritative_id) || !valid_source()) return Error(ErrorCategory::InvalidData,"native part palette source lifetime rejected");
	if (HasBit(image,PALETTE_MODIFIER_TRANSPARENT) || HasBit(palette,PALETTE_TEXT_RECOLOUR)) return Error(ErrorCategory::Unsupported,"native destination/text palette mode unsupported");
	const auto mode=GetBlitterMode(palette);
	if (mode!=BlitterMode::Normal && mode!=BlitterMode::ColourRemap) return Error(ErrorCategory::Unsupported,"native part palette mode unsupported");
	PartPaletteContext result{key,ordinal,palette,mode==BlitterMode::Normal?IndexedDrawMode::Normal:IndexedDrawMode::ColourRemap,{},this->context.indexed_source_epoch,remap_revision};
	if (mode==BlitterMode::Normal) {
		for (size_t i=0;i<result.remap.size();++i) result.remap[i]=uint8_t(i);
	} else {
		const auto id=GB(palette,0,PALETTE_WIDTH);
		if (GetSpriteType(id)!=SpriteType::Recolour) return Error(ErrorCategory::InvalidData,"native part palette is not a recolour sprite");
		const auto *bytes=GetNonSprite(id,SpriteType::Recolour)+1;
		std::copy_n(bytes,result.remap.size(),result.remap.begin());
	}
	if (!valid_source()) return Error(ErrorCategory::InvalidData,"native part palette source changed during capture");
	return result;
}
uint32_t OpenTTDWorldSource::Width() const { return this->IsSourceThread() ? Map::SizeX() : 0; }
uint32_t OpenTTDWorldSource::Height() const { return this->IsSourceThread() ? Map::SizeY() : 0; }
uint64_t OpenTTDWorldSource::Revision() const { return this->IsSourceThread() ? this->context.revision : 0; }

RenderObjectKey OpenTTDWorldSource::Key(RenderObjectCategory category, uint32_t id) const
{
	if (category == RenderObjectCategory::Tile && this->tile_epoch != 0) return {category, id, this->tile_epoch};
	const auto found = this->context.generations.find({category, id});
	return {category, id, found == this->context.generations.end() ? 0 : found->second};
}

ChunkSnapshot OpenTTDWorldSource::ReadChunk(ChunkAddress address) const
{
	ChunkSnapshot result;
	if (!this->IsSourceThread()) return result;
	const uint64_t origin_x = uint64_t{address.x} * 16;
	const uint64_t origin_y = uint64_t{address.y} * 16;
	if (origin_x >= Map::SizeX() || origin_y >= Map::SizeY()) return result;
	const uint32_t begin_x = origin_x == 0 ? 0 : origin_x - 1;
	const uint32_t begin_y = origin_y == 0 ? 0 : origin_y - 1;
	const uint32_t end_x = std::min<uint64_t>(origin_x + 17, Map::SizeX());
	const uint32_t end_y = std::min<uint64_t>(origin_y + 17, Map::SizeY());
	const size_t count = (end_x - begin_x) * (end_y - begin_y);
	result.terrain.reserve(count); result.infrastructure.reserve(count); result.devices.reserve(count);
	OpenTTDMapAdapter adapter;
	for (uint32_t y = begin_y; y < end_y; ++y) {
		for (uint32_t x = begin_x; x < end_x; ++x) {
			const TileIndex tile = TileXY(x, y);
			const auto key = this->Key(RenderObjectCategory::Tile, tile.base());
			TerrainRecord terrain{key, x, y};
			InfrastructureRecord infrastructure{key, x, y};
			DeviceRecord device{key, x, y};
			const auto tile_class = FromTileType(to_underlying(GetTileType(tile)));
			TileSample sample;
			if (tile_class != TileClass::Unknown) sample = adapter.Read(x, y);
			if (key.IsValid() && tile_class != TileClass::Unknown) {
				terrain.tile_class = tile_class;
				terrain.base_height = sample.base_height; terrain.slope = sample.slope;
				terrain.coast = sample.coast; terrain.field_type = sample.field_type;
				if (IsTileType(tile, TileType::Clear)) {
					terrain.ground = FromClearGround(to_underlying(GetClearGround(tile)));
					terrain.density = GetClearDensity(tile); terrain.snow = IsSnowTile(tile);
					terrain.desert_zone = GetTropicZone(tile) == TropicZone::Desert;
					const auto ground = GetClearGround(tile);
					if (ground == ClearGround::Fields) for (auto direction : {DiagDirection::NE, DiagDirection::SE, DiagDirection::SW, DiagDirection::NW})
						terrain.fence_styles |= GetFence(tile, direction) << (3 * to_underlying(direction));
					const auto hash = TileHash(x * TILE_SIZE, y * TILE_SIZE);
					if (ground == ClearGround::Rough && terrain.slope == 0) terrain.clear_variant = hash & 7;
					if (ground == ClearGround::Rocks && HasGrfMiscBit(GrfMiscBit::SecondRockyTileSet)) terrain.clear_variant = hash & 1;
				}
				if (IsTileType(tile, TileType::Trees)) {
					terrain.tree_ground = FromTreeGround(to_underlying(GetTreeGround(tile)));
					terrain.tree_density = GetTreeDensity(tile);
					if (GetTreeGround(tile) == TreeGround::Rough && terrain.slope == 0) terrain.clear_variant = TileHash(x * TILE_SIZE, y * TILE_SIZE) & 7;
				}
				if (HasTileWaterClass(tile)) terrain.water = FromWaterClass(to_underlying(GetWaterClass(tile)));
				infrastructure.road_bits = sample.road_bits; infrastructure.rail_bits = sample.rail_bits;
				if (MayHaveRoad(tile)) {
					infrastructure.road_type = GetRoadTypeRoad(tile); infrastructure.tram_type = GetRoadTypeTram(tile);
					if (IsNormalRoadTile(tile)) {
						infrastructure.road_connections = GetRoadBits(tile, RoadTramType::Road).base();
						infrastructure.tram_connections = GetRoadBits(tile, RoadTramType::Tram).base();
						infrastructure.road_disallowed = GetDisallowedRoadDirections(tile).base();
						infrastructure.roadworks = HasRoadWorks(tile);
					} else if (IsRoadDepotTile(tile) || IsAnyRoadStopTile(tile)) {
						infrastructure.road_connections = GetAnyRoadBits(tile, RoadTramType::Road).base();
						infrastructure.tram_connections = GetAnyRoadBits(tile, RoadTramType::Tram).base();
					} else {
						if (infrastructure.road_type != INVALID_ROADTYPE) infrastructure.road_connections = sample.road_bits;
						if (infrastructure.tram_type != INVALID_ROADTYPE) infrastructure.tram_connections = sample.road_bits;
					}
				}
				if (IsNormalRoadTile(tile) || IsLevelCrossingTile(tile)) {
					infrastructure.roadside = to_underlying(GetRoadside(tile)); infrastructure.snow_or_desert = IsOnSnowOrDesert(tile);
				}
				if (IsTileType(tile, TileType::Railway)) infrastructure.snow_or_desert = GetRailGroundType(tile) == RailGroundType::SnowOrDesert;
				if (IsTileType(tile, TileType::TunnelBridge)) infrastructure.snow_or_desert = HasTunnelBridgeSnowOrDesert(tile);
				infrastructure.rail_type = GetTileRailType(tile);
				infrastructure.has_foundation = sample.has_foundation;
				infrastructure.surface_base_height = sample.surface_base_height;
				infrastructure.surface_slope = sample.surface_slope;
				infrastructure.has_bridge = sample.has_bridge; infrastructure.bridge_ramp = sample.bridge_ramp;
				if (sample.has_bridge) {
					infrastructure.bridge_axis = sample.bridge_axis; infrastructure.bridge_transport = sample.bridge_transport;
					const TileIndex ramp = sample.bridge_ramp ? tile : GetNorthernBridgeEnd(tile);
					infrastructure.bridge_height = static_cast<uint16_t>(GetBridgeHeight(ramp));
				}
				infrastructure.fence_edges = sample.fence_edges;
				const auto route=[&](TileIndex head,TileIndex end) {
					RouteSpan span;span.start=head.base();span.end=end.base();span.tunnel=IsTunnel(head);
					span.direction=to_underlying(GetTunnelBridgeDirection(head));span.transport=to_underlying(GetTunnelBridgeTransportType(head));
					span.height=span.tunnel?TileHeight(head):GetBridgeHeight(head);
					span.type=span.tunnel?255:GetBridgeType(head);
					span.flat_ramp=!span.tunnel && HasBridgeFlatRamp(GetTileSlope(head),DiagDirToAxis(GetTunnelBridgeDirection(head)));
					span.rail_type=GetTileRailType(head);
					if(MayHaveRoad(head)){span.road_type=GetRoadTypeRoad(head);span.tram_type=GetRoadTypeTram(head);}
					return span;
				};
				if(IsTileType(tile,TileType::TunnelBridge))infrastructure.portal=route(tile,GetOtherTunnelBridgeEnd(tile));
				if(IsBridgeAbove(tile)) {
					const auto north=GetNorthernBridgeEnd(tile),south=GetSouthernBridgeEnd(tile);
					infrastructure.overhead=route(north,south);
					infrastructure.overhead.pillars=GetEffectiveBridgeTilePillarFlags(tile).base();
				}
				device.signal_bits = sample.signal_bits; device.signal_states = sample.signal_states;
				device.crossing = sample.crossing; device.crossing_barred = sample.crossing_barred;
				if (IsPlainRailTile(tile)) {
					device.owner = GetTileOwner(tile).base();
					device.reservations = GetRailReservationTrackBits(tile).base();
					if (HasSignals(tile)) for (Track track : GetTrackBits(tile)) if (HasSignalOnTrack(tile, track)) {
						device.signal_types |= uint32_t(to_underlying(GetSignalType(tile, track))) << (3 * to_underlying(track));
						device.signal_variants |= to_underlying(GetSignalVariant(tile, track)) << to_underlying(track);
					}
				} else if (device.crossing) {
					device.owner = GetTileOwner(tile).base();
					device.reservations = GetCrossingReservationTrackBits(tile).base();
				}
			}
			result.terrain.push_back(terrain); result.infrastructure.push_back(infrastructure); result.devices.push_back(device);
			if (IsTileType(tile, TileType::Trees)) {
				VegetationRecord vegetation{key, x, y};
				if (key.IsValid()) {
					vegetation.tree_count = GetTreeCount(tile); vegetation.tree_type = GetTreeType(tile);
					vegetation.growth = to_underlying(GetTreeGrowth(tile));
				}
				result.vegetation.push_back(vegetation);
			}
			if (sample.structure != StructureKind::None) {
				RenderObjectCategory category = RenderObjectCategory::Tile;
				uint32_t id = tile.base();
				switch (sample.structure) {
					case StructureKind::Station: case StructureKind::Airport: category = RenderObjectCategory::Station; id = sample.logical_id; break;
					case StructureKind::House: category = RenderObjectCategory::House; id = sample.logical_id; break;
					case StructureKind::Industry: category = RenderObjectCategory::Industry; id = sample.logical_id; break;
					case StructureKind::Object: category = RenderObjectCategory::Object; id = sample.logical_id; break;
					default: break;
				}
				StructureRecord structure{this->Key(category, id), x, y};
				if (structure.key.IsValid()) {
					structure.kind = FromStructureKind(to_underlying(sample.structure));
					structure.type_id = sample.type_id; structure.orientation = sample.orientation;
					structure.footprint_x = sample.footprint_x; structure.footprint_y = sample.footprint_y;
					structure.construction_state = sample.construction_state;
					structure.industry_gfx = sample.industry_gfx;
					structure.animation_frame = sample.animation_frame;
					structure.random_colour = sample.random_colour;
					structure.owner = sample.owner;
					// The native pictures of stations and depots take the colour of their owner.
					if (IsTileType(tile, TileType::Station) || IsRailDepotTile(tile) || IsRoadDepotTile(tile)) structure.owner = GetTileOwner(tile).base();
					if (IsAirportTile(tile)) structure.animation_frame = GetAnimationFrame(tile);
				}
				result.structures.push_back(structure);
			}
			if (IsTileType(tile, TileType::Water) && (IsShipDepot(tile) || IsLock(tile))) {
				const bool depot = IsShipDepot(tile);
				const auto part = depot ? to_underlying(GetShipDepotPart(tile)) : to_underlying(GetLockPart(tile));
				const auto direction = depot ? GetShipDepotDirection(tile) : GetLockDirection(tile);
				TileIndex anchor = tile;
				if (depot) anchor = GetShipDepotNorthTile(tile);
				else if (part == to_underlying(LockPart::Lower)) anchor += TileOffsByDiagDir(direction);
				else if (part == to_underlying(LockPart::Upper)) anchor -= TileOffsByDiagDir(direction);
				StructureRecord structure{this->Key(RenderObjectCategory::Tile, anchor.base()), x, y};
				if (structure.key.IsValid()) {
					structure.kind = depot ? StructureClass::ShipDepot : StructureClass::Lock;
					structure.type_id = part;
					structure.orientation = to_underlying(direction);
					if (depot) structure.owner = GetTileOwner(tile).base();
				}
				result.structures.push_back(structure);
			}
		}
	}
	return result;
}

/** Travel along a slope, as native ground vehicles keep it. */
static int8_t Incline(GroundVehicleFlags flags)
{
	return flags.Test(GroundVehicleFlag::GoingUp) ? 1 : flags.Test(GroundVehicleFlag::GoingDown) ? -1 : 0;
}

/** First sprite the game itself chose for a vehicle, or 0. */
static uint16_t SpritePicture(const Vehicle &vehicle)
{
	const auto &sequence = vehicle.sprite_cache.sprite_seq;
	return sequence.IsValid() ? uint16_t(sequence.seq[0].sprite & SPRITE_MASK) : 0;
}

EntitySnapshot OpenTTDWorldSource::ReadEntities() const
{
	EntitySnapshot result;
	if (!this->IsSourceThread()) return result;
	for (const Vehicle *vehicle : Vehicle::Iterate()) {
		const SourcePosition position{vehicle->x_pos, vehicle->y_pos, vehicle->z_pos};
		if (vehicle->type == VehicleType::Effect) {
			EffectRecord record;
			record.key = this->Key(RenderObjectCategory::Effect, vehicle->index.base()); record.position = position;
			if (record.key.IsValid()) {
				const auto *effect = static_cast<const EffectVehicle *>(vehicle);
				record.kind = FromEffectType(vehicle->subtype); record.direction = FromDirection(to_underlying(vehicle->direction));
				record.animation_state = effect->animation_state; record.animation_substate = effect->animation_substate;
				record.picture = SpritePicture(*vehicle); record.progress = vehicle->progress;
				record.status = vehicle->vehstatus.base();
			}
			result.effects.push_back(record);
		} else {
			VehicleRecord record;
			record.key = this->Key(RenderObjectCategory::Vehicle, vehicle->index.base()); record.position = position;
			if (record.key.IsValid()) {
				record.kind = FromVehicleType(to_underlying(vehicle->type)); record.subtype = vehicle->subtype;
				record.direction = FromDirection(to_underlying(vehicle->direction));
				record.engine_type = vehicle->engine_type.base(); record.owner = vehicle->owner.base(); record.status = vehicle->vehstatus.base();
				if (vehicle->type == VehicleType::Train) {
					const auto *train = Train::From(vehicle);
					record.reversed = train->flags.Test(VehicleRailFlag::Flipped) != train->IsRearDualheaded(); record.incline = Incline(train->gv_flags);
					if (train->IsEngine() || train->IsRearDualheaded()) {
						const Vehicle *nose = record.reversed ? train->Next() : train->Previous(), *tail = record.reversed ? train->Previous() : train->Next();
						record.free_end = nose == nullptr ? 1 : tail == nullptr ? -1 : 0;
					}
				} else if (vehicle->type == VehicleType::Road) {
					record.incline = Incline(RoadVehicle::From(vehicle)->gv_flags);
				} else if (vehicle->type == VehicleType::Disaster || (vehicle->type == VehicleType::Aircraft && vehicle->subtype == 6)) {
					record.picture = SpritePicture(*vehicle);
				}
				record.loaded = vehicle->cargo_cap != 0 && vehicle->cargo.StoredCount() >= vehicle->cargo_cap / 2U;
			}
			result.vehicles.push_back(record);
		}
	}
	return result;
}

} // namespace World3D::Snapshot
