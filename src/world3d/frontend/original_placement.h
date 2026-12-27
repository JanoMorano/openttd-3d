/* OpenTTD-3D, GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_ORIGINAL_PLACEMENT_H
#define WORLD3D_FRONTEND_ORIGINAL_PLACEMENT_H
#include "construction_intent.h"
#include <optional>
namespace World3D::Frontend {
/** Copy original toolbar/drag arguments on the GUI/game owner; never commit. */
std::optional<ConstructionIntent> ReadOriginalPlacementIntent(uint64_t epoch);
/** Route tools address the picked native head, retaining world-aligned sub-tile fractions. */
Vec3 OriginalPlacementPosition(const Picking::PickResult &,uint32_t map_width);
}
#endif
