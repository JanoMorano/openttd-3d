/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file transient_overlay.h Menus, dropdowns and tooltips over the 3D world (W05-010). */

#ifndef WORLD3D_BACKEND_TRANSIENT_OVERLAY_H
#define WORLD3D_BACKEND_TRANSIENT_OVERLAY_H

#include "overlay_uploader.h"
#include "result.h"
#include "viewport_hole.h"

#include "../../core/format.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace World3D::Backend {

/** What kind of short-lived surface a transient is. */
enum class TransientKind : uint8_t {
	Dropdown, ///< A dropdown list opened from a widget.
	Menu, ///< A toolbar menu.
	Tooltip, ///< A tooltip or hint, which takes no input.
};

/** Stable identifier of a kind. */
constexpr std::string_view TransientKindName(TransientKind kind)
{
	switch (kind) {
		case TransientKind::Dropdown: return "dropdown";
		case TransientKind::Menu: return "menu";
		case TransientKind::Tooltip: return "tooltip";
	}
	return "dropdown";
}

/**
 * The depth the first transient takes.
 *
 * It is far above any z OpenTTD's window manager hands an ordinary window, so
 * "in front of everything" needs no coordination with that order: a transient
 * is above every window there is, including one that sits above its own parent.
 */
inline constexpr int32_t TRANSIENT_BASE_Z = 1000000;

/** Whether a kind takes pointer input, or only shows something. */
constexpr bool TransientTakesInput(TransientKind kind) { return kind != TransientKind::Tooltip; }

/**
 * The menus, dropdowns and tooltips currently on screen.
 *
 * Three things make a transient different from an ordinary window, and all
 * three are what this class is for.
 *
 * It is **always in front**. A dropdown opened from a toolbar has to be drawn
 * over every window there is, including one that happens to sit above its
 * parent, so each new transient takes a depth above everything opened before
 * it.
 *
 * It **leaves nothing behind**. A window that closes stops being drawn, and on
 * the classic path the area under it is simply redrawn. Here the overlay still
 * holds its pixels, so closing one has to invalidate the bounds it occupied, or
 * the dropdown stays on screen over the 3D world until something else happens
 * to dirty that area.
 *
 * It **consumes the pointer**. A click inside an open dropdown belongs to the
 * dropdown, never to the window under it and never to the world; without that
 * rule the click would fall through to the terrain and start a construction
 * the player did not ask for.
 */
class TransientOverlay {
public:
	/** One transient on screen. */
	struct Entry {
		uint32_t id = 0;
		TransientKind kind = TransientKind::Dropdown;
		OverlayRect bounds;
		int32_t z = 0;
	};

	/** The depth the next transient will take: above everything opened so far. */
	int32_t NextDepth() const { return this->next_z; }

	/** How many transients are on screen. */
	size_t Count() const { return this->entries.size(); }
	bool IsEmpty() const { return this->entries.empty(); }

	/** The transients, in the order they were opened. */
	const std::vector<Entry> &Entries() const { return this->entries; }

	/**
	 * Opens @p id at @p bounds, above everything already on screen, and marks
	 * its area for upload.
	 */
	Status Open(uint32_t id, TransientKind kind, const OverlayRect &bounds, OverlayUploader &uploader)
	{
		if (bounds.IsEmpty()) return Failure(ErrorCategory::InvalidData, "a transient needs an area to be drawn in");
		if (this->Find(id) != nullptr) return Failure(ErrorCategory::InvalidData, fmt::format("transient {} is already open", id));
		this->entries.push_back(Entry{id, kind, bounds, this->next_z});
		++this->next_z;
		uploader.MarkDirty(bounds);
		++this->opened;
		return Status::Ok();
	}

	/**
	 * Moves @p id to @p bounds, marking both where it was and where it now is:
	 * a tooltip that follows the pointer would otherwise leave a copy of itself
	 * at every position it passed through.
	 */
	Status Move(uint32_t id, const OverlayRect &bounds, OverlayUploader &uploader)
	{
		if (bounds.IsEmpty()) return Failure(ErrorCategory::InvalidData, "a transient needs an area to be drawn in");
		Entry *entry = this->Find(id);
		if (entry == nullptr) return Failure(ErrorCategory::InvalidData, fmt::format("transient {} is not open", id));
		uploader.MarkDirty(entry->bounds);
		entry->bounds = bounds;
		uploader.MarkDirty(bounds);
		return Status::Ok();
	}

	/**
	 * Closes @p id and marks the bounds it occupied, so the next frame puts the
	 * 3D world back where it was.
	 */
	Status Close(uint32_t id, OverlayUploader &uploader)
	{
		for (size_t index = 0; index < this->entries.size(); ++index) {
			if (this->entries[index].id != id) continue;
			uploader.MarkDirty(this->entries[index].bounds);
			this->entries.erase(this->entries.begin() + index);
			++this->closed;
			if (this->entries.empty()) this->next_z = TRANSIENT_BASE_Z;
			return Status::Ok();
		}
		return Failure(ErrorCategory::InvalidData, fmt::format("transient {} is not open", id));
	}

	/** Closes every transient, marking each one's bounds. */
	void CloseAll(OverlayUploader &uploader)
	{
		for (const Entry &entry : this->entries) {
			uploader.MarkDirty(entry.bounds);
			++this->closed;
		}
		this->entries.clear();
		this->next_z = TRANSIENT_BASE_Z;
	}

	/**
	 * Which transient a pointer at @p x, @p y belongs to: the topmost one whose
	 * bounds hold the point and which takes input at all.
	 */
	const Entry *PointerOwner(int32_t x, int32_t y) const
	{
		const Entry *owner = nullptr;
		for (const Entry &entry : this->entries) {
			if (!TransientTakesInput(entry.kind)) continue;
			if (!entry.bounds.Contains(x, y)) continue;
			if (owner == nullptr || entry.z > owner->z) owner = &entry;
		}
		return owner;
	}

	/** Whether a pointer there is consumed before anything else sees it. */
	bool ConsumesPointer(int32_t x, int32_t y) const { return this->PointerOwner(x, y) != nullptr; }

	/** The transients as windows, for the hole computation. */
	std::vector<OverlayWindow> AsWindows() const
	{
		std::vector<OverlayWindow> windows;
		windows.reserve(this->entries.size());
		for (const Entry &entry : this->entries) windows.push_back(OverlayWindow{entry.bounds, entry.z, true});
		return windows;
	}

	uint64_t Opened() const { return this->opened; }
	uint64_t Closed() const { return this->closed; }

	/** One line for a support dump. */
	std::string Describe() const
	{
		return fmt::format("{} transient(s) on screen, {} opened and {} closed", this->entries.size(), this->opened, this->closed);
	}

private:
	Entry *Find(uint32_t id)
	{
		for (Entry &entry : this->entries) {
			if (entry.id == id) return &entry;
		}
		return nullptr;
	}

	std::vector<Entry> entries;
	int32_t next_z = TRANSIENT_BASE_Z;
	uint64_t opened = 0;
	uint64_t closed = 0;
};

}

#endif /* WORLD3D_BACKEND_TRANSIENT_OVERLAY_H */
