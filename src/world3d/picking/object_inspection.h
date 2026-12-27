/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_PICKING_OBJECT_INSPECTION_H
#define WORLD3D_PICKING_OBJECT_INSPECTION_H
#include "pick_result.h"
namespace World3D::Picking {
enum class InspectionWindow : uint8_t { Town,Industry,Station,Waypoint,Depot,Company,Land };
struct ObjectInspectionTarget {InspectionWindow window;uint32_t id;PickTile tile;uint8_t vehicle_type=255;};
/** Game/UI input owner holds native game state; returned values own no pointers. */
std::optional<ObjectInspectionTarget> ResolveObjectInspection(const PickResult &,uint64_t world_epoch);
std::optional<ObjectInspectionTarget> ResolveObjectInspectionKey(RenderObjectKey,uint64_t world_epoch);
bool OpenObjectInspection(const PickResult &,uint64_t world_epoch);
bool OpenObjectInspectionKey(RenderObjectKey,uint64_t world_epoch);
}
#endif
