/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/world_presenter.h"
#include "../world3d/backend/null_backend.h"
#include <chrono>
#include <thread>
using namespace World3D;
using namespace World3D::Frontend;
namespace {
class PublicationSource final : public Snapshot::WorldSource {
public:
	uint32_t Width() const override { return 64; }
	uint32_t Height() const override { return 64; }
	uint64_t Revision() const override { return 1; }
	Snapshot::EntitySnapshot ReadEntities() const override { return {}; }
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress key) const override
	{
		Snapshot::ChunkSnapshot out; const auto bounds = Landscape::BuildChunkBounds(key, 64, 64);
		for (int64_t y = std::max(int64_t{0}, bounds->apron.y0); y < std::min(int64_t{64}, bounds->apron.y1); ++y)
			for (int64_t x = std::max(int64_t{0}, bounds->apron.x0); x < std::min(int64_t{64}, bounds->apron.x1); ++x) {
				Snapshot::TerrainRecord t{{RenderObjectCategory::Tile, uint32_t(y * 64 + x), 17}, uint32_t(x), uint32_t(y)};
				t.tile_class = Snapshot::TileClass::Clear; t.ground = Snapshot::GroundClass::Grass; t.density = 3;
				out.terrain.push_back(t); out.infrastructure.push_back({t.key, t.x, t.y}); out.devices.push_back({t.key, t.x, t.y});
			}
		return out;
	}
};
GeneratedWorld Publication(uint64_t ticket = 1, uint64_t epoch = 7)
{
	PublicationSource source; Snapshot::SnapshotBuilder builder;
	return {ticket, 202512, builder.BuildAfterTick(source, {}, {}, {}, epoch)};
}
CameraFrame PublicationCamera()
{
	const CameraDomain domain{{{0, 0, 0}, {64, 0, 64}}, 1}; auto state = InitialCameraState(domain); REQUIRE(state);
	state->distance = 100; const auto matrices = BuildCameraMatrices(*state, domain); REQUIRE(matrices);
	return {*matrices, {640, 640, 640, 640}, 1};
}
void PublicationSettle(WorldPresenter &presenter, const GeneratedWorld &world, const CameraFrame &camera)
{
	const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(30);
	do {
		REQUIRE(presenter.Present(world, camera)); const auto stats = presenter.Statistics();
		if (stats.render_batches && stats.ready_batches == stats.render_batches && !stats.pending_jobs) return;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	} while (std::chrono::steady_clock::now() < until);
	FAIL("world publication resources did not settle");
}
}
TEST_CASE("W37-004 completed immutable roots own bounded resources and repeated deliveries are quiet")
{
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({640, 640, 640, 640}));
	WorldPresenter presenter(backend); auto world = Publication(); const auto camera = PublicationCamera();
	PublicationSettle(presenter, world, camera); CHECK(presenter.Ticket() == 1); CHECK(presenter.Epoch() == 7);
	const auto ready = presenter.Statistics(); CHECK(ready.render_batches <= 256); CHECK(ready.ready_batches > 0); CHECK(backend.Objects()->LiveCount() > 0);
	for (int i = 0; i < 20; ++i) REQUIRE(presenter.Present(world, camera));
	CHECK(presenter.Statistics().uploads == ready.uploads); CHECK(presenter.Statistics().terrain_builds == ready.terrain_builds);
	std::weak_ptr<const Snapshot::WorldSnapshot> held = world.snapshot; world.snapshot.reset(); CHECK_FALSE(held.expired());
	REQUIRE(presenter.Clear()); CHECK(held.expired()); CHECK(backend.Meshes()->LiveCount() == 0); CHECK(backend.Materials()->LiveCount() == 0);
	CHECK(backend.Objects()->LiveCount() == 0); CHECK(backend.Instances()->LiveCount() == 0); CHECK(backend.State() == Backend::LifecycleState::Ready);
}
TEST_CASE("W37-004 malformed stale and retired publications cannot allocate or resurrect resources")
{
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({640, 640, 640, 640})); WorldPresenter presenter(backend);
	const auto world = Publication(); const auto camera = PublicationCamera();
	for (int invalid = 0; invalid < 9; ++invalid) {
		auto bad = world; auto root = std::make_shared<Snapshot::WorldSnapshot>(*world.snapshot); auto frame = camera;
		if (invalid == 0) bad.ticket = 0;
		if (invalid == 1) root->world_epoch = 0;
		if (invalid == 2) root->revision = 0;
		if (invalid == 3) root->schema_version = 0;
		if (invalid == 4) root->chunks = std::make_shared<const Snapshot::ChunkDomainsMap>();
		if (invalid == 5) root->presentation.reset();
		if (invalid == 6) frame.surface_generation = 0;
		if (invalid == 7) frame.matrices.view_projection.values[0] = std::numeric_limits<float>::quiet_NaN();
		bad.snapshot = invalid == 8 ? nullptr : root;
		CHECK_FALSE(presenter.Present(bad, frame)); CHECK(backend.Meshes()->LiveCount() == 0); CHECK(presenter.Epoch() == 0);
	}
	PublicationSettle(presenter, world, camera); const auto objects = backend.Objects()->LiveCount();
	CHECK_FALSE(presenter.Present(Publication(2, 6), camera)); CHECK_FALSE(presenter.Present(Publication(2, 7), camera));
	auto changed = camera; changed.surface_generation = 2; CHECK_FALSE(presenter.Present(world, changed));
	CHECK(backend.Objects()->LiveCount() == objects); REQUIRE(presenter.Clear()); REQUIRE(presenter.Clear());
	CHECK_FALSE(presenter.Present(world, camera)); PublicationSettle(presenter, Publication(2, 8), camera); REQUIRE(presenter.Clear());
}

TEST_CASE("W40-004 live immutable root refresh changes displayed terrain and retires stale revisions")
{
	class LiveSource final : public Snapshot::WorldSource {
	public:
		uint64_t revision=1;
		uint8_t height=0;
		uint32_t Width() const override { return 64; }
		uint32_t Height() const override { return 64; }
		uint64_t Revision() const override { return revision; }
		Snapshot::EntitySnapshot ReadEntities() const override { return {}; }
		Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress key) const override {
			auto out=PublicationSource{}.ReadChunk(key); for (auto &tile : out.terrain) tile.base_height=height; return out;
		}
	} source;
	Snapshot::SnapshotBuilder builder;
	const auto original=builder.BuildAfterTick(source,{}, {}, {},7);
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({640,640,640,640})); WorldPresenter presenter(backend);
	const auto camera=PublicationCamera(); GeneratedWorld world{1,123,original}; PublicationSettle(presenter,world,camera);
	const auto before=presenter.PickGeometry(); REQUIRE(before); REQUIRE_FALSE(before->empty());
	const auto original_builds=presenter.Statistics().component_builds[0];
	source.revision=2; source.height=1;
	const Snapshot::WorldDirtyEvent dirty{Snapshot::DirtyCategory::Terrain,Snapshot::TileDirtyRectangle{0,0,64,64}};
	const auto changed=builder.BuildAfterTick(source,{&dirty,1},{},{},7); REQUIRE(changed); REQUIRE(changed->revision>original->revision);
	// Live commands must reach the first next frame, not eventually become ready.
	REQUIRE(presenter.Refresh(changed,camera));
	REQUIRE(presenter.Statistics().component_builds[0]>=original_builds+changed->chunks->size());
	const auto after=presenter.PickGeometry(); REQUIRE(after); REQUIRE_FALSE(after->empty());
	const auto highest=[](const auto &facets) { float height=-INFINITY; for (auto &triangle : facets) for (auto p : triangle.positions) height=std::max(height,p.y); return height; };
	CHECK(highest(*before)==0); CHECK(highest(*after)==Approx(.25f)); // Apron/skirts may extend below the top.
	CHECK(presenter.Ticket()==1); CHECK(presenter.Epoch()==7);
	const auto stats=presenter.Statistics(); REQUIRE(presenter.Refresh(changed,camera));
	CHECK(presenter.Statistics().uploads==stats.uploads);
	CHECK_FALSE(presenter.Refresh(original,camera)); CHECK_FALSE(presenter.Refresh({},camera));
	auto bad=std::make_shared<Snapshot::WorldSnapshot>(*changed); CHECK_FALSE(presenter.Refresh(bad,camera));
	++bad->revision; ++bad->world_epoch; CHECK_FALSE(presenter.Refresh(bad,camera));
	bad->world_epoch=7; bad->chunks=std::make_shared<const Snapshot::ChunkDomainsMap>(); CHECK_FALSE(presenter.Refresh(bad,camera));
	bool rejected=false; std::thread worker([&] { rejected=!presenter.Refresh(changed,camera); }); worker.join(); CHECK(rejected);
	CHECK(presenter.PickGeometry()==after); REQUIRE(presenter.Clear());
}
