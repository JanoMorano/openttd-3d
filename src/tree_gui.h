/* OpenTTD-3D, GNU GPL version 2. */
#ifndef TREE_GUI_H
#define TREE_GUI_H
#include <cstdint>
#include <optional>
/** Active normal planting only; forest brushes are compound original actions. */
std::optional<uint8_t> GetTreePlacementPreviewType();
#endif
