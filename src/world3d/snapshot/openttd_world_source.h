/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file openttd_world_source.h Owned metadata context for game-thread source capture. */

#ifndef WORLD3D_SNAPSHOT_OPENTTD_WORLD_SOURCE_H
#define WORLD3D_SNAPSHOT_OPENTTD_WORLD_SOURCE_H

#include "world_source.h"
#include "openttd_snapshot_runtime.h"
#include "../backend/result.h"
#include <map>
#include <string>
#include <thread>
#include <utility>

namespace World3D::Snapshot {

/** Owned native selection evidence, not admission to the pinned OpenGFX atlas. */
struct NativeGrassSource {
	PartPaletteContext palette;
	uint32_t image = 0, local_id = 0;
	uint8_t climate = 0;
	std::string origin_file;
	bool palette_remap = false;
};

/** Supplied by lifecycle/builder owners in008/010; never inferred from ticks or IDs. */
struct SourceCaptureContext {
	uint64_t revision = 0;
	std::map<std::pair<RenderObjectCategory, uint32_t>, uint64_t> generations;
	IndexedSourceStamp indexed_source_stamp{};
	uint64_t indexed_source_epoch = 0;
	std::shared_ptr<const GrassSpriteSource> cached_grass_source;
};

/**
 * Construct on the game thread. Owns metadata,not map/pool pointers; capture is synchronous.
 * IsSourceThread checks affinity,not a video-driver registration. Wrong-thread reads
 * return zero metadata/empty payloads before touching simulation state.
 */
class OpenTTDWorldSource final : public WorldSource {
public:
	/** Nonzero tile_epoch supplies the authoritative map-wide tile generation. */
	explicit OpenTTDWorldSource(SourceCaptureContext context, uint64_t tile_epoch = 0);
	bool IsSourceThread() const;
	uint32_t Width() const override;
	uint32_t Height() const override;
	uint64_t Revision() const override;
	ChunkSnapshot ReadChunk(ChunkAddress address) const override;
	EntitySnapshot ReadEntities() const override;
	std::optional<GrassSpriteSource> ReadGrassSpriteSource() const override;
	Backend::Result<PartPaletteContext> CapturePartPalette(RenderObjectKey key,uint32_t ordinal,uint32_t image,uint32_t palette,uint64_t remap_revision) const;
	Backend::Result<NativeGrassSource> CaptureFlatGrassSource(RenderObjectKey key) const;

private:
	RenderObjectKey Key(RenderObjectCategory category, uint32_t id) const;
	const SourceCaptureContext context;
	const uint64_t tile_epoch;
	const std::thread::id source_thread;
};

} // namespace World3D::Snapshot

#endif /* WORLD3D_SNAPSHOT_OPENTTD_WORLD_SOURCE_H */
