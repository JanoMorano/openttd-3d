/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "selection.h"
namespace World3D::Frontend {
void SelectionState::Route(const UI::UiInputResult &input, const std::optional<Picking::PickResult> &hit, const Snapshot::WorldSnapshot &snapshot)
{
	if (input.consumed || input.cancel_world || input.action || !input.world ||
		input.world->kind != UI::UiEventKind::Down || input.world->button != UI::UiButton::Left) return;
	if (hit) this->Select(*hit, snapshot); else this->Clear();
}
void SelectionState::Refresh(const Snapshot::WorldSnapshot &snapshot)
{
	if (snapshot.schema_version != Snapshot::SchemaVersion || !snapshot.world_epoch || !snapshot.revision ||
		!snapshot.width || !snapshot.height || !snapshot.chunks) {
		this->epoch = this->revision = 0; this->roots.clear(); this->Clear(); return;
	}
	if (snapshot.world_epoch == this->epoch && snapshot.revision <= this->revision) return;
	if (snapshot.world_epoch != this->epoch) this->Clear();
	this->epoch = snapshot.world_epoch; this->revision = snapshot.revision; this->roots.clear();
	const auto add = [&](RenderObjectKey key, uint32_t x, uint32_t y) {
		if (key.IsValid() && x < snapshot.width && y < snapshot.height) this->roots[key].insert({x, y});
	};
	for (const auto &[key, chunk] : *snapshot.chunks) {
		if (chunk.terrain) for (const auto &tile : *chunk.terrain)
			if (tile.tile_class != Snapshot::TileClass::Void) add(tile.key, tile.x, tile.y);
		if (chunk.structures) for (const auto &part : *chunk.structures) add(part.key, part.x, part.y);
		if (chunk.vegetation) for (const auto &tree : *chunk.vegetation) add(tree.key, tree.x, tree.y);
	}
	if (this->current) {
		const auto found = this->roots.find(this->current->key);
		if (found == this->roots.end()) this->Clear(); else this->current->tile = *found->second.begin();
	}
}
bool SelectionState::Select(const Picking::PickResult &hit, const Snapshot::WorldSnapshot &snapshot)
{
	this->Refresh(snapshot); this->Clear();
	if (!Picking::ValidPick(hit) || snapshot.world_epoch != this->epoch || snapshot.revision != this->revision) return false;
	const auto found = this->roots.find(hit.key);
	if (found == this->roots.end() || !found->second.contains(hit.tile)) return false;
	this->current = SelectionTarget{hit.key, *found->second.begin()}; return true;
}
bool SelectionState::Cycle(const Snapshot::WorldSnapshot &snapshot, bool forward)
{
	this->Refresh(snapshot);
	if (this->roots.empty() || snapshot.world_epoch != this->epoch || snapshot.revision != this->revision) return false;
	auto at = this->current ? this->roots.find(this->current->key) : this->roots.end();
	if (forward) { if (at == this->roots.end() || ++at == this->roots.end()) at = this->roots.begin(); }
	else { if (at == this->roots.begin() || at == this->roots.end()) at = this->roots.end(); --at; }
	this->current = SelectionTarget{at->first, *at->second.begin()}; return true;
}
}
