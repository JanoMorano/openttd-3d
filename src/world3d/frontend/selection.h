/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_SELECTION_H
#define WORLD3D_FRONTEND_SELECTION_H
#include "contracts.h"
#include "../picking/pick_result.h"
#include "../ui/input.h"
#include <set>

namespace World3D::Frontend {
struct SelectionTarget {
	RenderObjectKey key;
	Picking::PickTile tile;
	bool operator==(const SelectionTarget &) const = default;
};
/** Logical snapshot roots only; never a mesh handle or a borrowed native entity. */
class SelectionState {
public:
	void Refresh(const Snapshot::WorldSnapshot &);
	bool Select(const Picking::PickResult &, const Snapshot::WorldSnapshot &);
	void Route(const UI::UiInputResult &, const std::optional<Picking::PickResult> &, const Snapshot::WorldSnapshot &);
	bool Cycle(const Snapshot::WorldSnapshot &, bool forward = true);
	void Clear() { this->current.reset(); }
	const std::optional<SelectionTarget> &Current() const { return this->current; }
private:
	uint64_t epoch = 0, revision = 0;
	std::map<RenderObjectKey, std::set<Picking::PickTile>> roots;
	std::optional<SelectionTarget> current;
};
}
#endif
