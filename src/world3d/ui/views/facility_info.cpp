/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../../stdafx.h"
#include "facility_info.h"
#include "../../../station_base.h"
#include "../../../station_map.h"
#include "../../../depot_base.h"
#include "../../../depot_func.h"
#include "../../../industry.h"
#include <limits>
namespace World3D::UI {
std::optional<FacilityInfo> ReadFacilityInfo(const NativeInfoQueries &queries, RenderObjectKey key, uint64_t epoch)
{
	if (!queries.IsOwner() || !key.IsValid() || !epoch || Snapshot::CurrentSourceKey(RenderObjectCategory::Tile, 0).generation != epoch ||
		Snapshot::CurrentSourceKey(key.category, key.authoritative_id) != key) return {};
	FacilityInfo out; out.key = key; out.epoch = epoch;
	const Station *station = nullptr;
	if (key.category == RenderObjectCategory::Station) {
		if (key.authoritative_id > std::numeric_limits<uint16_t>::max()) return {};
		const auto *base = BaseStation::GetIfValid(StationID{uint16_t(key.authoritative_id)});
		if (!base || !Station::IsExpected(base)) return {};
		station = static_cast<const Station *>(base);
	} else if (key.category == RenderObjectCategory::Tile) {
		const TileIndex tile{key.authoritative_id}; if (!IsValidTile(tile) || !IsDepotTile(tile)) return {};
		out.vehicle_type = to_underlying(GetDepotVehicleType(tile));
		if (IsHangarTile(tile)) {
			station = Station::GetByTile(tile); out.kind = FacilityKind::Hangar;
		} else {
			const auto *depot = Depot::GetIfValid(GetDepotIndex(tile)); if (!depot || !IsValidTile(depot->xy)) return {};
			out.kind = FacilityKind::Depot; out.native_id = depot->index.base(); out.lifetime = Snapshot::CurrentDepotIncarnation(out.native_id);
			if (!out.lifetime) return {};
			out.tile = {TileX(depot->xy), TileY(depot->xy)}; out.owner = GetTileOwner(depot->xy).base();
			out.key = Snapshot::CurrentSourceKey(RenderObjectCategory::Tile, depot->xy.base()); return out;
		}
	} else return {};
	if (!station || !station->facilities.Any() || !IsValidTile(station->xy)) return {};
	out.key = Snapshot::CurrentSourceKey(RenderObjectCategory::Station, station->index.base()); if (!out.key.IsValid()) return {};
	out.native_id = station->index.base(); out.lifetime = out.key.generation; out.owner = station->owner.base(); out.facilities = station->facilities.base();
	out.tile = {TileX(station->xy), TileY(station->xy)};
	for (uint8_t cargo = 0; cargo < NUM_CARGO; ++cargo) {
		const auto &goods = station->goods[cargo];
		InfoCargo copied{cargo, goods.TotalCount(), goods.status.base(), goods.rating, goods.link_graph.base(), goods.node, {}};
		if (goods.HasData()) {
			const auto *packets = goods.GetData().cargo.Packets();
			for (auto group = packets->begin(); group != packets->end(); ++group) {
				uint32_t amount = 0;
				for (const auto *packet : group->second) amount += packet->Count();
				copied.next_hops.push_back({group->first.base(), amount});
			}
		}
		out.cargo.push_back(std::move(copied));
	}
	if (!station->catchment_tiles.IsEmpty()) {
		for (const TileIndex tile : station->catchment_tiles) out.catchment.push_back({TileX(tile), TileY(tile)});
	}
	for (const auto &entry : station->industries_near) out.industries.push_back({entry.industry->index.base(), entry.distance});
	return out;
}
}
