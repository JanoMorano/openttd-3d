/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../../stdafx.h"
#include "structure_info.h"
#include "../../picking/object_inspection.h"
#include "../../../town.h"
#include "../../../industry.h"
#include "../../../object_base.h"
namespace World3D::UI {
std::optional<StructureInfo> ReadStructureInfo(const NativeInfoQueries &queries, RenderObjectKey key, uint64_t epoch)
{
	if (!queries.IsOwner()) return {};
	const auto target = Picking::ResolveObjectInspectionKey(key, epoch); if (!target) return {};
	StructureInfo out; out.key = key; out.epoch = epoch; out.native_id = target->id; out.tile = target->tile;
	switch (target->window) {
		case Picking::InspectionWindow::Town: {
			const auto *town = Town::Get(TownID{uint16_t(target->id)});
			out.key = Snapshot::CurrentSourceKey(RenderObjectCategory::Town, target->id); if (!out.key.IsValid()) return {};
			out.kind = StructureInfoKind::Town; out.tile = {TileX(town->xy), TileY(town->xy)};
			out.population = town->cache.population; out.houses = town->cache.num_houses; out.owner = OWNER_TOWN.base(); break;
		}
		case Picking::InspectionWindow::Industry: {
			const auto *industry = Industry::Get(IndustryID{uint16_t(target->id)});
			out.kind = StructureInfoKind::Industry; out.owner = industry->owner.base(); out.type = industry->type;
			for (const auto &cargo : industry->produced) out.production.push_back({cargo.cargo, cargo.history[LAST_MONTH].production});
			break;
		}
		case Picking::InspectionWindow::Company:
		case Picking::InspectionWindow::Land: {
			if (key.category != RenderObjectCategory::Object) return {};
			const auto *object = Object::Get(ObjectID{key.authoritative_id});
			out.kind = target->window == Picking::InspectionWindow::Company ? StructureInfoKind::Headquarters : StructureInfoKind::Object;
			out.tile = {TileX(object->location.tile), TileY(object->location.tile)}; out.type = object->type; out.owner = GetTileOwner(object->location.tile).base();
			const auto land = queries.ReadLandInfo(Snapshot::CurrentSourceKey(RenderObjectCategory::Tile, object->location.tile.base()), epoch); if (!land) return {};
			out.description = land->description; if (out.kind == StructureInfoKind::Object) out.native_id = key.authoritative_id;
			break;
		}
		default: return {};
	}
	return out;
}
}
