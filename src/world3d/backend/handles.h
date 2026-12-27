/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file handles.h Opaque, generation-checked handles to backend resources (W04-005). */

#ifndef WORLD3D_BACKEND_HANDLES_H
#define WORLD3D_BACKEND_HANDLES_H

#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>
#include <vector>

namespace World3D::Backend {

/** The resource families a backend owns. Each one gets its own handle type. */
enum class ResourceKind : uint8_t {
	Mesh,
	Material,
	Texture,
	Instance,
	Object,
};

/** Stable identifier of a resource family, for logs and diagnostics. */
constexpr std::string_view ResourceKindName(ResourceKind kind)
{
	switch (kind) {
		case ResourceKind::Mesh: return "mesh";
		case ResourceKind::Material: return "material";
		case ResourceKind::Texture: return "texture";
		case ResourceKind::Instance: return "instance";
		case ResourceKind::Object: return "object";
	}
	return "mesh";
}

/**
 * A reference to one backend resource: an index into the backend's table plus
 * the generation that table slot had when the handle was issued. The pair is
 * what makes stale use detectable — a destroyed slot bumps its generation, so
 * a handle kept across the destroy no longer matches and is rejected instead
 * of silently addressing whatever was created there next.
 *
 * A default-constructed handle is the invalid handle and its value is zero, so
 * zero-initialised memory never looks like a live resource.
 *
 * The kind is a template parameter, so a mesh handle and a texture handle are
 * unrelated types: passing one where the other is expected does not compile,
 * rather than addressing the wrong table at runtime.
 */
template <ResourceKind KIND>
class ResourceHandle {
public:
	static constexpr ResourceKind kind = KIND;

	constexpr ResourceHandle() = default;

	/** Rebuilds a handle from a value that Value() produced. */
	static constexpr ResourceHandle FromValue(uint64_t value) { return ResourceHandle(value); }

	/** The whole handle as one integer; zero exactly when invalid. */
	constexpr uint64_t Value() const { return this->value; }

	/** Whether this handle could ever name a resource. */
	constexpr bool IsValid() const { return this->value != 0; }
	constexpr explicit operator bool() const { return this->IsValid(); }

	/** Which slot the handle names; meaningless when invalid. */
	constexpr uint32_t Index() const { return static_cast<uint32_t>(this->value & 0xFFFFFFFFu) - 1u; }

	/** Which generation of that slot; meaningless when invalid. */
	constexpr uint32_t Generation() const { return static_cast<uint32_t>(this->value >> 32); }

	constexpr bool operator==(const ResourceHandle &other) const = default;

private:
	friend class ResourceTableBase;
	template <ResourceKind, typename> friend class ResourceTable;

	constexpr explicit ResourceHandle(uint64_t value) : value(value) {}

	/* (generation << 32) | (index + 1): the +1 keeps slot 0 from looking invalid. */
	uint64_t value = 0;
};

using MeshHandle = ResourceHandle<ResourceKind::Mesh>;
using MaterialHandle = ResourceHandle<ResourceKind::Material>;
using TextureHandle = ResourceHandle<ResourceKind::Texture>;
using InstanceHandle = ResourceHandle<ResourceKind::Instance>;
using ObjectHandle = ResourceHandle<ResourceKind::Object>;

/**
 * The table behind one resource family: it owns the values, issues handles for
 * them and rejects every handle that no longer matches its slot.
 *
 * Destroyed slots are reused, which is what keeps indices dense, and every
 * reuse bumps the slot's generation, which is what keeps stale handles
 * detectable. A slot that has been through 2^32 - 1 generations is retired
 * rather than wrapped, so a generation can never repeat on a live slot.
 */
template <ResourceKind KIND, typename T>
class ResourceTable {
public:
	using Handle = ResourceHandle<KIND>;

	/** Stores @p value and returns the handle naming it. */
	Handle Create(T value)
	{
		if (!this->free_slots.empty()) {
			const uint32_t index = this->free_slots.back();
			this->free_slots.pop_back();
			Slot &slot = this->slots[index];
			slot.value = std::move(value);
			slot.live = true;
			++this->live_count;
			return Handle((static_cast<uint64_t>(slot.generation) << 32) | (static_cast<uint64_t>(index) + 1u));
		}
		this->slots.push_back(Slot{std::move(value), 1, true});
		++this->live_count;
		const uint64_t index = this->slots.size() - 1u;
		return Handle((static_cast<uint64_t>(1) << 32) | (index + 1u));
	}

	/** Whether @p handle still names a live resource of this table. */
	bool IsLive(Handle handle) const { return this->Find(handle) != nullptr; }

	/** The stored value, or nullptr when the handle is invalid or stale. */
	const T *Get(Handle handle) const { return this->Find(handle); }
	T *Get(Handle handle) { return const_cast<T *>(this->Find(handle)); }

	/**
	 * Releases what @p handle names. Returns false when the handle was invalid
	 * or already stale, so a double destroy is reported rather than silently
	 * freeing whatever took the slot over.
	 */
	bool Destroy(Handle handle)
	{
		const T *found = this->Find(handle);
		if (found == nullptr) return false;
		Slot &slot = this->slots[handle.Index()];
		slot.value = T{};
		slot.live = false;
		--this->live_count;
		/* Retire rather than wrap: a repeated generation would make a stale
		 * handle look live again. */
		if (slot.generation == std::numeric_limits<uint32_t>::max()) return true;
		++slot.generation;
		this->free_slots.push_back(handle.Index());
		return true;
	}

	/** How many resources this table currently holds. */
	size_t LiveCount() const { return this->live_count; }

	/** How many slots exist, live or free; the table's high-water mark. */
	size_t SlotCount() const { return this->slots.size(); }

private:
	struct Slot {
		T value{};
		uint32_t generation = 1; ///< Starts at 1, so a live slot never encodes generation 0.
		bool live = false;
	};

	const T *Find(Handle handle) const
	{
		if (!handle.IsValid()) return nullptr;
		const uint32_t index = handle.Index();
		if (index >= this->slots.size()) return nullptr;
		const Slot &slot = this->slots[index];
		if (!slot.live || slot.generation != handle.Generation()) return nullptr;
		return &slot.value;
	}

	std::vector<Slot> slots;
	std::vector<uint32_t> free_slots;
	size_t live_count = 0;
};

}

#endif /* WORLD3D_BACKEND_HANDLES_H */
