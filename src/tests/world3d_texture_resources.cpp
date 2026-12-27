/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/backend/texture_resources.h"
#include "../world3d/backend/null_backend.h"
#include <limits>
#include <map>
#include <thread>
#include "../safeguards.h"

using namespace World3D::Backend;
using namespace World3D::Scene;

/* C1 API contract (no GPU/shader acceptance):
 * Scene::TextureFormat::{RGBA8_sRGB,R8_UNorm}; TextureDescriptor owns
 * uint32_t width,height; TextureFormat format; std::vector<uint8_t> bytes.
 * Backend::TextureInfo owns TextureDescriptor descriptor; bool dynamic;
 * size_t native_pins. TextureResources(LifecycleGuard&,RenderThreadGuard&,ITextureStorage*,
 * bool record_only=false): Create(const TextureDescriptor&,bool)->Result<TextureHandle>,
 * Update(handle,const TextureDescriptor&), Destroy(handle), Unpin(handle),
 * ReleaseAll(), InvalidateForResize()->Status; Info(handle)->Result<TextureInfo>; LiveCount()->size_t;
 * PinNative(handle)->Result<uint64_t>; InvalidateAfterDeviceTeardown()->void.
 * ITextureStorage has CreateNativeTexture(const TextureDescriptor&,bool)
 * ->Result<uint64_t>, UpdateNativeTexture(uint64_t,const TextureDescriptor&)
 * ->Status, DestroyNativeTexture(uint64_t)->Status. Create/Update/Info/Destroy/
 * PinNative require Ready; Unpin is thread-only CPU cleanup; ReleaseAll/resize
 * cleanup allow Ready/Suspended, never InFrame. Final invalidation follows device
 * destruction, issues no native calls and never reuses a generation ticket.
 */
namespace {
struct TextureStorage final : ITextureStorage {
	uint64_t next = 10;
	int creates = 0, updates = 0, destroys = 0;
	bool fail_create = false, fail_update = false, fail_destroy = false;
	std::map<uint64_t, TextureDescriptor> live;
	Result<uint64_t> CreateNativeTexture(const TextureDescriptor &d, bool) override
	{
		++creates;
		if (fail_create) return Error(ErrorCategory::DeviceLost, "injected texture create failure");
		live.emplace(next, d);
		return next++;
	}
	Status UpdateNativeTexture(uint64_t token, const TextureDescriptor &d) override
	{
		++updates;
		if (fail_update) return Failure(ErrorCategory::DeviceLost, "injected texture update failure");
		if (!live.contains(token)) return Failure(ErrorCategory::InvalidData, "unknown texture token");
		live[token] = d;
		return Status::Ok();
	}
	Status DestroyNativeTexture(uint64_t token) override
	{
		++destroys;
		if (fail_destroy) return Failure(ErrorCategory::DeviceLost, "injected texture destroy failure");
		return live.erase(token) == 1 ? Status::Ok() : Failure(ErrorCategory::InvalidData, "unknown texture token");
	}
};
struct TextureFixture {
	LifecycleGuard lifecycle;
	RenderThreadGuard thread;
	TextureStorage storage;
	TextureResources textures{lifecycle, thread, &storage};
	explicit TextureFixture(bool ready = true)
	{
		thread.Claim();
		if (ready) lifecycle.Completed(LifecycleCall::Initialize);
	}
};
TextureDescriptor IndexedTexture() { return {2, 2, TextureFormat::R8_UNorm, {0, 80, 198, 254}}; }
}

TEST_CASE("W44-008 texture resources own exact tight bytes in both formats")
{
	TextureFixture f;
	TextureDescriptor rgba{2, 1, TextureFormat::RGBA8_sRGB, {1, 2, 3, 4, 5, 6, 7, 8}};
	auto a = f.textures.Create(rgba, false); REQUIRE(a);
	rgba.bytes[0] = 99;
	auto info = f.textures.Info(a.Value()); REQUIRE(info);
	CHECK(info.Value().descriptor.width == 2);
	CHECK(info.Value().descriptor.height == 1);
	CHECK(info.Value().descriptor.format == TextureFormat::RGBA8_sRGB);
	CHECK((info.Value().descriptor.bytes == std::vector<uint8_t>{1, 2, 3, 4, 5, 6, 7, 8}));
	CHECK_FALSE(info.Value().dynamic);
	CHECK(info.Value().native_pins == 0);
	const auto layout = f.textures.Layout(a.Value()); REQUIRE(layout);
	CHECK(layout.Value().width == 2); CHECK(layout.Value().height == 1); CHECK(layout.Value().format == TextureFormat::RGBA8_sRGB);
	info.Value().descriptor.bytes[1] = 99;
	CHECK(f.textures.Info(a.Value()).Value().descriptor.bytes[1] == 2);
	auto b = f.textures.Create(IndexedTexture(), true); REQUIRE(b);
	const auto indexed_layout = f.textures.Layout(b.Value()); REQUIRE(indexed_layout);
	CHECK(indexed_layout.Value().width == 2); CHECK(indexed_layout.Value().height == 2); CHECK(indexed_layout.Value().format == TextureFormat::R8_UNorm);
	CHECK((f.textures.Info(b.Value()).Value().descriptor.bytes == std::vector<uint8_t>{0, 80, 198, 254}));
	CHECK(f.textures.Info(b.Value()).Value().dynamic);
	CHECK(f.storage.live.begin()->second.bytes[0] == 1);
	REQUIRE(f.textures.ReleaseAll());
	CHECK(f.textures.LiveCount() == 0);
	CHECK(f.storage.live.empty());
}

TEST_CASE("W44-008 texture validation Ready and thread guards precede storage")
{
	TextureFixture f(false);
	CHECK_FALSE(f.textures.Create(IndexedTexture(), true));
	CHECK_FALSE(f.textures.Layout({}));
	CHECK(f.storage.creates == 0);
	f.lifecycle.Completed(LifecycleCall::Initialize);
	for (auto bad : {TextureDescriptor{0, 2, TextureFormat::R8_UNorm, {}},
			TextureDescriptor{2, 2, TextureFormat::R8_UNorm, {1, 2, 3}},
			TextureDescriptor{2, 1, TextureFormat::RGBA8_sRGB, {1, 2}},
			TextureDescriptor{1, 1, static_cast<TextureFormat>(255), {1}},
			TextureDescriptor{std::numeric_limits<uint32_t>::max(), std::numeric_limits<uint32_t>::max(), TextureFormat::RGBA8_sRGB, {1}}}) {
		CHECK_FALSE(f.textures.Create(bad, false));
	}
	CHECK(f.storage.creates == 0);
	auto created = f.textures.Create(IndexedTexture(), true); REQUIRE(created);
	bool rejected = false;
	std::thread worker([&] {
		rejected = !f.textures.Create(IndexedTexture(), true) && !f.textures.Info(created.Value()) && !f.textures.Layout(created.Value()) &&
			!f.textures.Update(created.Value(), IndexedTexture()) && !f.textures.Destroy(created.Value()) &&
			!f.textures.PinNative(created.Value()) && !f.textures.Unpin(created.Value()) && !f.textures.ReleaseAll();
		f.textures.InvalidateAfterDeviceTeardown();
	});
	worker.join(); CHECK(rejected);
	CHECK(f.textures.Info(created.Value()));
	CHECK(f.storage.creates == 1); CHECK(f.storage.updates == 0); CHECK(f.storage.destroys == 0);
	f.lifecycle.Completed(LifecycleCall::BeginFrame);
	CHECK_FALSE(f.textures.Info(created.Value()));
	CHECK_FALSE(f.textures.Layout(created.Value()));
	CHECK_FALSE(f.textures.Update(created.Value(), IndexedTexture()));
	CHECK_FALSE(f.textures.Destroy(created.Value()));
	f.lifecycle.Completed(LifecycleCall::EndFrame);
	CHECK(f.textures.Layout(created.Value()));
	f.lifecycle.Completed(LifecycleCall::Suspend);
	CHECK_FALSE(f.textures.Create(IndexedTexture(), false));
	CHECK_FALSE(f.textures.PinNative(created.Value()));
	f.lifecycle.Completed(LifecycleCall::Resume);
	REQUIRE(f.textures.ReleaseAll());
}

TEST_CASE("W44-008 texture updates preserve layout and rollback failed storage calls")
{
	TextureFixture f;
	f.storage.fail_create = true;
	CHECK_FALSE(f.textures.Create(IndexedTexture(), true));
	CHECK(f.textures.LiveCount() == 0); CHECK(f.storage.live.empty());
	f.storage.fail_create = false;
	auto dynamic = f.textures.Create(IndexedTexture(), true), immutable = f.textures.Create(IndexedTexture(), false);
	REQUIRE(dynamic); REQUIRE(immutable);
	CHECK_FALSE(f.textures.Update(immutable.Value(), IndexedTexture()));
	CHECK_FALSE(f.textures.Update(dynamic.Value(), {4, 1, TextureFormat::R8_UNorm, {1, 2, 3, 4}}));
	CHECK_FALSE(f.textures.Update(dynamic.Value(), {2, 2, TextureFormat::RGBA8_sRGB, std::vector<uint8_t>(16, 1)}));
	CHECK_FALSE(f.textures.Update(dynamic.Value(), {2, 2, TextureFormat::R8_UNorm, {1, 2, 3}}));
	CHECK(f.storage.updates == 0);
	auto changed = IndexedTexture(); changed.bytes = {255, 227, 1, 0};
	f.storage.fail_update = true;
	CHECK_FALSE(f.textures.Update(dynamic.Value(), changed));
	CHECK((f.textures.Info(dynamic.Value()).Value().descriptor.bytes == std::vector<uint8_t>{0, 80, 198, 254}));
	CHECK((f.storage.live.begin()->second.bytes == std::vector<uint8_t>{0, 80, 198, 254}));
	f.storage.fail_update = false;
	REQUIRE(f.textures.Update(dynamic.Value(), changed));
	changed.bytes[0] = 17;
	CHECK((f.textures.Info(dynamic.Value()).Value().descriptor.bytes == std::vector<uint8_t>{255, 227, 1, 0}));
	f.storage.fail_destroy = true;
	CHECK_FALSE(f.textures.Destroy(dynamic.Value()));
	CHECK(f.textures.Info(dynamic.Value())); CHECK(f.textures.LiveCount() == 2);
	CHECK_FALSE(f.textures.ReleaseAll()); CHECK(f.textures.LiveCount() == 2);
	f.storage.fail_destroy = false;
	REQUIRE(f.textures.ReleaseAll()); CHECK(f.storage.live.empty());
	CHECK_FALSE(f.textures.Destroy(dynamic.Value()));
}

TEST_CASE("W44-008 texture pins preserve ownership until unpinned or confirmed device teardown")
{
	TextureFixture f;
	auto created = f.textures.Create(IndexedTexture(), false); REQUIRE(created);
	auto token = f.textures.PinNative(created.Value()); REQUIRE(token);
	CHECK(f.storage.live.contains(token.Value()));
	CHECK(f.textures.Info(created.Value()).Value().native_pins == 1);
	CHECK_FALSE(f.textures.Destroy(created.Value()));
	CHECK_FALSE(f.textures.ReleaseAll());
	CHECK(f.storage.destroys == 0);
	REQUIRE(f.textures.Unpin(created.Value()));
	CHECK_FALSE(f.textures.Unpin(created.Value()));
	REQUIRE(f.textures.Destroy(created.Value()));
	auto replacement = f.textures.Create(IndexedTexture(), false); REQUIRE(replacement);
	CHECK(replacement.Value() != created.Value());
	CHECK_FALSE(f.textures.PinNative(created.Value()));
	CHECK_FALSE(f.textures.Unpin(created.Value()));
	REQUIRE(f.textures.PinNative(replacement.Value()));
	f.lifecycle.Lost();
	f.storage.live.clear(); // Scripted device destruction, before CPU invalidation.
	const int destroys = f.storage.destroys;
	f.textures.InvalidateAfterDeviceTeardown();
	CHECK(f.textures.LiveCount() == 0); CHECK(f.storage.destroys == destroys);
	f.lifecycle.Completed(LifecycleCall::Initialize);
	auto next_epoch = f.textures.Create(IndexedTexture(), false); REQUIRE(next_epoch);
	CHECK(next_epoch.Value() != replacement.Value());
	CHECK_FALSE(f.textures.Info(replacement.Value()));
	REQUIRE(f.textures.ReleaseAll());
}

TEST_CASE("W44-008 texture cleanup allows Suspended while Unpin remains thread-only")
{
	TextureFixture f;
	auto created = f.textures.Create(IndexedTexture(), false); REQUIRE(created);
	REQUIRE(f.textures.PinNative(created.Value())); REQUIRE(f.textures.PinNative(created.Value()));
	f.lifecycle.Completed(LifecycleCall::BeginFrame);
	CHECK_FALSE(f.textures.ReleaseAll()); CHECK_FALSE(f.textures.InvalidateForResize());
	REQUIRE(f.textures.Unpin(created.Value()));
	CHECK(f.storage.destroys == 0); CHECK(f.textures.LiveCount() == 1);
	f.lifecycle.Completed(LifecycleCall::EndFrame);
	f.lifecycle.Completed(LifecycleCall::Suspend);
	REQUIRE(f.textures.Unpin(created.Value()));
	REQUIRE(f.textures.InvalidateForResize());
	CHECK(f.textures.LiveCount() == 0); CHECK(f.storage.live.empty());
	REQUIRE(f.textures.ReleaseAll());
	f.lifecycle.Completed(LifecycleCall::Resume);
	CHECK_FALSE(f.textures.Info(created.Value()));
	auto next = f.textures.Create(IndexedTexture(), false); REQUIRE(next);
	f.lifecycle.Completed(LifecycleCall::Suspend);
	REQUIRE(f.textures.ReleaseAll()); CHECK(f.storage.live.empty());
}

TEST_CASE("W44-008 texture handles reject foreign owners named resources and backend epochs")
{
	NullRenderBackend a, b;
	REQUIRE(a.Initialize({100, 100, 100, 100})); REQUIRE(b.Initialize({100, 100, 100, 100}));
	IRenderBackend &facade = a;
	auto *ta = facade.Textures(), *tb = b.Textures(); REQUIRE(ta); REQUIRE(tb);
	auto ha = ta->Create(IndexedTexture(), false), hb = tb->Create(IndexedTexture(), false); REQUIRE(ha); REQUIRE(hb);
	CHECK(ha.Value() != hb.Value());
	CHECK_FALSE(tb->Info(ha.Value())); CHECK_FALSE(tb->Destroy(ha.Value()));
	CHECK_FALSE(ta->Info(hb.Value())); CHECK_FALSE(ta->Update(hb.Value(), IndexedTexture()));
	CHECK_FALSE(tb->Layout(ha.Value())); CHECK_FALSE(ta->Layout(hb.Value()));
	CHECK_FALSE(tb->PinNative(ha.Value())); CHECK_FALSE(tb->Unpin(ha.Value()));
	CHECK(tb->Info(hb.Value()));
	auto named = a.CreateTexture("legacy"); REQUIRE(named);
	CHECK(named.Value() != ha.Value()); CHECK_FALSE(ta->Info(named.Value())); CHECK_FALSE(ta->PinNative(named.Value()));
	CHECK_FALSE(ta->Layout(named.Value()));
	REQUIRE(a.Resize({200, 200, 200, 200}));
	CHECK_FALSE(ta->Info(ha.Value()));
	CHECK_FALSE(ta->Layout(ha.Value()));
	auto resized = ta->Create(IndexedTexture(), false); REQUIRE(resized); CHECK(resized.Value() != ha.Value());
	REQUIRE(a.DestroyTexture(named.Value()));
	REQUIRE(a.Shutdown()); CHECK(ta->LiveCount() == 0);
	CHECK_FALSE(ta->Layout(resized.Value()));
	NullRenderBackend c;
	REQUIRE(c.Initialize({100, 100, 100, 100}));
	auto *tc = c.Textures(); REQUIRE(tc);
	CHECK_FALSE(tc->Info(ha.Value())); CHECK_FALSE(tc->Info(resized.Value()));
	CHECK_FALSE(tc->Layout(ha.Value())); CHECK_FALSE(tc->Layout(resized.Value()));
	auto replacement = tc->Create(IndexedTexture(), false); REQUIRE(replacement);
	CHECK(replacement.Value() != ha.Value()); CHECK(replacement.Value() != resized.Value());
	CHECK_FALSE(tc->Destroy(resized.Value())); CHECK(tc->Info(replacement.Value()));
	REQUIRE(c.Shutdown()); REQUIRE(b.Shutdown());
}

TEST_CASE("W44-008 texture record-only storage still owns bytes and unavailable native storage fails")
{
	LifecycleGuard lifecycle; RenderThreadGuard thread; thread.Claim(); lifecycle.Completed(LifecycleCall::Initialize);
	TextureResources unavailable(lifecycle, thread, nullptr), recorded(lifecycle, thread, nullptr, true);
	auto missing = unavailable.Create(IndexedTexture(), false); REQUIRE_FALSE(missing);
	CHECK(missing.GetError().Category() == ErrorCategory::Unsupported);
	auto d = IndexedTexture(); auto created = recorded.Create(d, false); REQUIRE(created);
	d.bytes.clear(); CHECK(recorded.Info(created.Value()).Value().descriptor.bytes.size() == 4);
	REQUIRE(recorded.ReleaseAll());
}
