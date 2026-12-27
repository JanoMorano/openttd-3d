/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_PICKING_VEHICLE_INSPECTION_H
#define WORLD3D_PICKING_VEHICLE_INSPECTION_H
#include "pick_result.h"
namespace World3D {
/** Game-state owner only; UINT32_MAX stops. Stores a full key,not a native pointer. */
bool FollowVehicle(uint32_t id);
std::optional<RenderObjectKey> FollowedVehicle();
}
namespace World3D::Picking {
std::optional<RenderObjectKey> ResolveVehiclePrimaryKey(RenderObjectKey,uint64_t epoch);
/** Owned primary ID only; caller holds native game state during resolution. */
std::optional<uint32_t> ResolveVehicleInspection(const PickResult &,uint64_t epoch);
bool OpenVehicleInspection(const PickResult &,uint64_t epoch);
bool OpenVehicleInspectionKey(RenderObjectKey,uint64_t epoch);
}
#endif
