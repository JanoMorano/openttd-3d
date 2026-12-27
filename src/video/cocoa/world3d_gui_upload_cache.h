/* Native GUI upload byte comparison and bounded staging regions (W09-039). */
#ifndef WORLD3D_GUI_UPLOAD_CACHE_H
#define WORLD3D_GUI_UPLOAD_CACHE_H

#include "world3d_gui_frame_capture.h"
#include "world3d_gui_parallel_rows.h"
#include <algorithm>
#include <cstring>
#include <span>

struct World3DGuiUploadMetrics {
	uint64_t bytes = 0;
	uint32_t regions = 0;
	uint32_t largest_region_bytes = 0;
};

class World3DGuiUploadCache {
public:
	bool Reset(uint32_t width, uint32_t height)
	{
		if (width == 0 || height == 0 || uint64_t(width) * height > 33554432u) return false;
		this->pixels = std::vector<uint8_t>(size_t(width) * height * 4u, 0);
		this->valid = std::vector<uint8_t>(size_t((width + 1023) / 1024) * ((height + 1023) / 1024), 0);
		this->width = width;
		this->height = height;
		this->last = {};
		return true;
	}
	template <typename Upload>
	bool Update(std::span<const uint8_t> rgba, uint32_t pitch, World3DGuiCaptureRect dirty, Upload upload)
	{
		this->last = {};
		if (this->width == 0 || pitch < this->width || uint64_t(pitch) * this->height * 4u > rgba.size() ||
			dirty.left < 0 || dirty.top < 0 || dirty.left >= dirty.right || dirty.top >= dirty.bottom ||
			dirty.right > int(this->width) || dirty.bottom > int(this->height)) return false;
		/* Compare the tiles side by side, then upload the changed ones in order. */
		struct Tile { World3DGuiCaptureRect tile, part, changed; size_t index; };
		std::vector<Tile> tiles;
		for (int top = dirty.top / 1024 * 1024; top < dirty.bottom; top += 1024) {
			for (int left = dirty.left / 1024 * 1024; left < dirty.right; left += 1024) {
				const World3DGuiCaptureRect tile{left, top, std::min(left + 1024, int(this->width)), std::min(top + 1024, int(this->height))};
				const World3DGuiCaptureRect part{std::max(left, dirty.left), std::max(top, dirty.top), std::min(tile.right, dirty.right), std::min(tile.bottom, dirty.bottom)};
				tiles.push_back({tile, part, part, size_t(top / 1024) * ((this->width + 1023) / 1024) + left / 1024});
			}
		}
		auto compare = [&](size_t number) {
			const auto &part = tiles[number].part;
			if (!this->valid[tiles[number].index]) return;
			World3DGuiCaptureRect changed{part.right, part.bottom, part.left, part.top};
			for (int y = part.top; y < part.bottom; ++y) {
				const auto *source = rgba.data() + (size_t(y) * pitch + part.left) * 4u;
				const auto *old = this->pixels.data() + (size_t(y) * this->width + part.left) * 4u;
				if (std::memcmp(source, old, size_t(part.right - part.left) * 4u) == 0) continue;
				for (int x = part.left; x < part.right; ++x) {
					const size_t offset = size_t(x - part.left) * 4u;
					if (std::memcmp(source + offset, old + offset, 4u) == 0) continue;
					changed.left = std::min(changed.left, x); changed.right = std::max(changed.right, x + 1);
					changed.top = std::min(changed.top, y); changed.bottom = std::max(changed.bottom, y + 1);
				}
			}
			tiles[number].changed = changed;
		};
		ForEachWorld3DGuiBand(tiles.size(), compare);
		{
			for (const auto &[tile, part, changed, index] : tiles) {
				if (changed.left >= changed.right || changed.top >= changed.bottom) continue;
				if (!upload(changed)) return false;
				for (int y = changed.top; y < changed.bottom; ++y)
					std::memcpy(this->pixels.data() + (size_t(y) * this->width + changed.left) * 4u,
						rgba.data() + (size_t(y) * pitch + changed.left) * 4u, size_t(changed.right - changed.left) * 4u);
				if (part.left == tile.left && part.top == tile.top && part.right == tile.right && part.bottom == tile.bottom) this->valid[index] = 1;
				const uint32_t bytes = uint32_t(changed.right - changed.left) * (changed.bottom - changed.top) * 4u;
				this->last.bytes += bytes;
				++this->last.regions;
				this->last.largest_region_bytes = std::max(this->last.largest_region_bytes, bytes);
			}
		}
		return true;
	}
	World3DGuiUploadMetrics Last() const { return this->last; }
	size_t StorageBytes() const { return this->pixels.capacity() + this->valid.capacity(); }

private:
	uint32_t width = 0, height = 0;
	std::vector<uint8_t> pixels, valid;
	World3DGuiUploadMetrics last{};
};

#endif
