/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "vehicle_inspection.h"
#include "../snapshot/openttd_snapshot_runtime.h"
#include "../../vehicle_base.h"
#include "../../vehicle_func.h"
#include "../../vehicle_gui.h"
#include "../../debug.h"
#include "../../safeguards.h"
namespace World3D::Picking {
std::optional<RenderObjectKey> ResolveVehiclePrimaryKey(RenderObjectKey key,uint64_t epoch) {
	if(!key.IsValid() || key.category!=RenderObjectCategory::Vehicle ||
		!epoch || Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation!=epoch ||
		Snapshot::CurrentSourceKey(RenderObjectCategory::Vehicle,key.authoritative_id)!=key)return {};
	const auto *vehicle=Vehicle::GetIfValid(VehicleID{key.authoritative_id});
	if(!vehicle || !IsCompanyBuildableVehicleType(vehicle))return {};
	const auto *front=vehicle->First();
	const auto primary=Snapshot::CurrentSourceKey(RenderObjectCategory::Vehicle,front->index.base());
	if(!front->IsPrimaryVehicle() || !primary.IsValid())return {};
	return primary;
}
std::optional<uint32_t> ResolveVehicleInspection(const PickResult &hit,uint64_t epoch) {
	if(!ValidPick(hit) || hit.layer!=PickLayer::Vehicle)return {};
	const auto primary=ResolveVehiclePrimaryKey(hit.key,epoch);return primary?std::optional(primary->authoritative_id):std::nullopt;
}
bool OpenVehicleInspection(const PickResult &hit,uint64_t epoch) {
	const auto id=ResolveVehicleInspection(hit,epoch);
	if(!id) {Debug(Facility::Misc, Severity::Warning,"World3D vehicle inspection rejected stale/missing id={} generation={}",hit.key.authoritative_id,hit.key.generation);return false;}
	return OpenVehicleInspectionKey(hit.key,epoch);
}
bool OpenVehicleInspectionKey(RenderObjectKey key,uint64_t epoch) {
	const auto primary=ResolveVehiclePrimaryKey(key,epoch);if(!primary)return false;
	ShowVehicleViewWindow(Vehicle::Get(VehicleID{primary->authoritative_id}));return true;
}
}
