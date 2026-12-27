/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/backend/material_resources.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/backend/texture_resources.h"
#include "../world3d/backend/indexed_material_publication.h"
#include <map>
#include <thread>
#include "../safeguards.h"

using namespace World3D::Backend;
using namespace World3D::Scene;
namespace {
struct MaterialsFixture {
	LifecycleGuard lifecycle;
	RenderThreadGuard thread;
	MaterialResources materials{lifecycle, thread, nullptr, true};
	MaterialsFixture() { thread.Claim(); lifecycle.Completed(LifecycleCall::Initialize); }
};
}

TEST_CASE("W08-006 equal references survive independent update and destruction")
{
	MaterialsFixture f;
	MaterialDescriptor descriptor;
	auto a = f.materials.Create(descriptor), b = f.materials.Create(descriptor);
	REQUIRE(a); REQUIRE(b);
	CHECK(a.Value() != b.Value());
	CHECK(f.materials.LiveCount() == 2);
	CHECK(f.materials.UniqueCount() == 1);
	descriptor.base_colour = {0.25f, 0.5f, 0.75f, 1};
	REQUIRE(f.materials.Update(a.Value(), descriptor));
	CHECK(f.materials.UniqueCount() == 2);
	CHECK(f.materials.Info(b.Value()).Value().descriptor.base_colour[0] == 1);
	descriptor.base_colour[0] = 0;
	CHECK(f.materials.Info(a.Value()).Value().descriptor.base_colour[0] == 0.25f);
	REQUIRE(f.materials.Destroy(a.Value()));
	CHECK(f.materials.UniqueCount() == 1);
	REQUIRE(f.materials.Info(b.Value()));
	CHECK_FALSE(f.materials.Info(a.Value()));
	REQUIRE(f.materials.Destroy(b.Value()));
	CHECK(f.materials.UniqueCount() == 0);
	CHECK(f.materials.LiveCount() == 0);
	auto reused = f.materials.Create({}); REQUIRE(reused);
	CHECK(reused.Value() != b.Value());
	f.materials.ReleaseAll();
	CHECK_FALSE(f.materials.Info(reused.Value()));
}

TEST_CASE("W08-006 modes and immutable properties retain their values")
{
	MaterialsFixture f;
	for (int mode = 0; mode < 4; ++mode) {
		MaterialDescriptor d;
		d.mode = static_cast<MaterialMode>(mode);
		d.base_colour = {0.2f, 0.3f, 0.4f, 0.5f};
		d.roughness = 0.7f; d.metalness = 0.8f; d.alpha_cutoff = 0.9f;
		d.double_sided = true; d.cast_shadows = false; d.receive_shadows = false;
		auto created = f.materials.Create(d); REQUIRE(created);
		auto info = f.materials.Info(created.Value()); REQUIRE(info);
		CHECK(info.Value().descriptor.mode == d.mode);
		CHECK(info.Value().descriptor.base_colour == d.base_colour);
		CHECK(info.Value().descriptor.roughness == 0.7f);
		CHECK(info.Value().descriptor.metalness == 0.8f);
		CHECK(info.Value().descriptor.alpha_cutoff == 0.9f);
		CHECK(info.Value().descriptor.double_sided);
		CHECK_FALSE(info.Value().descriptor.cast_shadows);
		CHECK_FALSE(info.Value().descriptor.receive_shadows);
		CHECK(info.Value().queue == (mode == 2 ? MaterialQueue::Transparent : MaterialQueue::Opaque));
	}
	CHECK(f.materials.UniqueCount() == 4);
}

TEST_CASE("W08-006 invalid calls leave shared materials unchanged")
{
	MaterialsFixture f;
	auto created = f.materials.Create({}); REQUIRE(created);
	MaterialDescriptor bad; bad.roughness = -1;
	auto invalid = f.materials.Update(created.Value(), bad);
	REQUIRE_FALSE(invalid); CHECK(invalid.GetError().Category() == ErrorCategory::InvalidData);
	bad = {}; bad.texture = TextureHandle::FromValue(1);
	CHECK_FALSE(f.materials.Create(bad));
	CHECK_FALSE(f.materials.Update({}, {}));
	CHECK_FALSE(f.materials.Destroy({}));
	Status other = Status::Ok();
	std::thread worker([&] { other = f.materials.Destroy(created.Value()); }); worker.join();
	REQUIRE_FALSE(other); CHECK(other.GetError().Category() == ErrorCategory::Internal);
	f.lifecycle.Completed(LifecycleCall::BeginFrame);
	CHECK_FALSE(f.materials.Update(created.Value(), {}));
	f.lifecycle.Completed(LifecycleCall::EndFrame);
	CHECK(f.materials.LiveCount() == 1);
	CHECK(f.materials.UniqueCount() == 1);
	CHECK(f.materials.Info(created.Value()).Value().descriptor.roughness == 0.5f);
}

TEST_CASE("W08-006 backend extension shares the legacy handle namespace")
{
	NullRenderBackend backend;
	REQUIRE(backend.Initialize({100, 100, 100, 100}));
	IRenderBackend &facade = backend;
	auto *materials = facade.Materials(); REQUIRE(materials);
	auto named = backend.CreateMaterial("legacy"); REQUIRE(named);
	auto first = materials->Create({}); REQUIRE(first);
	CHECK(named.Value() != first.Value());
	CHECK_FALSE(materials->Info(named.Value()));
	REQUIRE(backend.Resize({200, 200, 200, 200}));
	CHECK_FALSE(materials->Info(first.Value()));
	REQUIRE(backend.DestroyMaterial(named.Value()));
	REQUIRE(backend.Shutdown());
	CHECK(materials->LiveCount() == 0);
}

TEST_CASE("W08-006 failed native replacement retains ownership without phantom references")
{
	struct Storage final : IMaterialStorage {
		uint64_t next = 1;
		bool fail_destroy = false;
		std::vector<uint64_t> live;
		Result<uint64_t> CreateNativeMaterial(const MaterialDescriptor &) override { live.push_back(next); return next++; }
		Status DestroyNativeMaterial(uint64_t token) override {
			if (fail_destroy) return Failure(ErrorCategory::DeviceLost, "fixture device unavailable");
			if (std::erase(live, token) != 1) return Failure(ErrorCategory::InvalidData, "unknown token");
			return Status::Ok();
		}
	} storage;
	LifecycleGuard lifecycle; RenderThreadGuard thread; thread.Claim(); lifecycle.Completed(LifecycleCall::Initialize);
	MaterialResources materials(lifecycle, thread, &storage);
	auto a = materials.Create({}), b = materials.Create({}); REQUIRE(a); REQUIRE(b);
	CHECK(storage.live.size() == 1);
	REQUIRE(materials.Destroy(b.Value())); CHECK(storage.live.size() == 1);
	storage.fail_destroy = true;
	MaterialDescriptor next; next.base_colour[0] = 0.3f;
	CHECK_FALSE(materials.Update(a.Value(), next));
	CHECK(materials.Info(a.Value()).Value().descriptor.base_colour[0] == 1);
	CHECK(materials.LiveCount() == 1);
	storage.fail_destroy = false;
	auto recovered = materials.Create(next); REQUIRE(recovered);
	REQUIRE(materials.Destroy(recovered.Value()));
	REQUIRE(materials.Destroy(a.Value()));
	CHECK(materials.UniqueCount() == 0);
	CHECK(storage.live.empty());
}

namespace {
/* C1 appends TextureResources *textures=nullptr after record_only in the
 * existing MaterialResources constructor. IMaterialStorage gains the default
 * Unsupported CreateNativeTexturedMaterial(const MaterialDescriptor&,uint64_t)
 * ->Result<uint64_t>; the uint64_t is a resolved pinned native texture token.
 * Pin lifetime follows the unique native material, including rollback orphans.
 */
struct TexturedMaterialStorage final : IMaterialStorage, ITextureStorage {
	uint64_t next_texture = 100, next_material = 200;
	int textured_creates = 0, plain_creates = 0;
	int destroys = 0;
	bool fail_create = false, fail_destroy = false;
	uint64_t fail_destroy_token = 0;
	std::vector<uint64_t> textures;
	std::map<uint64_t, uint64_t> materials;
	Result<uint64_t> CreateNativeTexture(const TextureDescriptor &, bool) override { textures.push_back(next_texture); return next_texture++; }
	Status UpdateNativeTexture(uint64_t, const TextureDescriptor &) override { return Failure(ErrorCategory::Unsupported, "immutable fixture texture"); }
	Status DestroyNativeTexture(uint64_t token) override { return std::erase(textures, token) == 1 ? Status::Ok() : Failure(ErrorCategory::InvalidData, "unknown texture"); }
	Result<uint64_t> CreateNativeMaterial(const MaterialDescriptor &) override { ++plain_creates; materials.emplace(next_material, 0); return next_material++; }
	Result<uint64_t> CreateNativeTexturedMaterial(const MaterialDescriptor &, uint64_t texture_token) override
	{
		++textured_creates;
		if (fail_create) return Error(ErrorCategory::DeviceLost, "injected material create failure");
		if (std::find(textures.begin(), textures.end(), texture_token) == textures.end()) return Error(ErrorCategory::InvalidData, "unresolved native texture");
		materials.emplace(next_material, texture_token);
		return next_material++;
	}
	Status DestroyNativeMaterial(uint64_t token) override
	{
		++destroys;
		if (fail_destroy || token == fail_destroy_token) return Failure(ErrorCategory::DeviceLost, "injected material destroy failure");
		return materials.erase(token) == 1 ? Status::Ok() : Failure(ErrorCategory::InvalidData, "unknown material");
	}
};
struct TexturedMaterialsFixture {
	LifecycleGuard lifecycle;
	RenderThreadGuard thread;
	TexturedMaterialStorage storage;
	TextureResources textures{lifecycle, thread, &storage};
	MaterialResources materials{lifecycle, thread, &storage, false, &textures};
	TexturedMaterialsFixture() { thread.Claim(); lifecycle.Completed(LifecycleCall::Initialize); }
	Result<TextureHandle> Texture() { return textures.Create({1, 1, TextureFormat::RGBA8_sRGB, {17, 31, 47, 255}}, false); }
};
}

TEST_CASE("W44-008 materials retain each unique texture binding across reference updates")
{
	TexturedMaterialsFixture f;
	auto ta = f.Texture(), tb = f.Texture(); REQUIRE(ta); REQUIRE(tb);
	MaterialDescriptor d; d.texture = ta.Value();
	auto a = f.materials.Create(d), b = f.materials.Create(d); REQUIRE(a); REQUIRE(b);
	CHECK(f.materials.LiveCount() == 2); CHECK(f.materials.UniqueCount() == 1);
	CHECK(f.storage.textured_creates == 1); CHECK(f.storage.plain_creates == 0);
	CHECK(f.storage.materials.begin()->second == f.storage.textures.front());
	CHECK(f.textures.Info(ta.Value()).Value().native_pins == 1);
	CHECK_FALSE(f.textures.Destroy(ta.Value()));
	d.texture = tb.Value(); REQUIRE(f.materials.Update(a.Value(), d));
	CHECK(f.materials.Info(b.Value()).Value().descriptor.texture == ta.Value());
	CHECK(f.textures.Info(ta.Value()).Value().native_pins == 1);
	CHECK(f.textures.Info(tb.Value()).Value().native_pins == 1);
	REQUIRE(f.materials.Destroy(b.Value()));
	CHECK(f.textures.Info(ta.Value()).Value().native_pins == 0);
	REQUIRE(f.textures.Destroy(ta.Value()));
	CHECK_FALSE(f.textures.Destroy(tb.Value()));
	REQUIRE(f.materials.Destroy(a.Value()));
	REQUIRE(f.textures.Destroy(tb.Value()));
	CHECK(f.storage.materials.empty()); CHECK(f.storage.textures.empty());
}

TEST_CASE("W44-008 material binding rejects foreign stale and missing texture owners")
{
	TexturedMaterialsFixture a, b;
	auto ta = a.Texture(), tb = b.Texture(); REQUIRE(ta); REQUIRE(tb);
	MaterialDescriptor d; d.texture = ta.Value();
	CHECK_FALSE(b.materials.Create(d));
	MaterialResources no_owner(a.lifecycle, a.thread, &a.storage);
	CHECK_FALSE(no_owner.Create(d));
	REQUIRE(a.textures.Destroy(ta.Value()));
	CHECK_FALSE(a.materials.Create(d));
	CHECK(a.storage.textured_creates == 0); CHECK(b.storage.textured_creates == 0);
	CHECK(b.textures.Info(tb.Value()).Value().native_pins == 0);
	REQUIRE(b.textures.Destroy(tb.Value()));
	TextureResources recorded(a.lifecycle, a.thread, nullptr, true);
	MaterialResources materials(a.lifecycle, a.thread, nullptr, true, &recorded);
	auto own = recorded.Create({1, 1, TextureFormat::R8_UNorm, {198}}, false); REQUIRE(own);
	d.texture = own.Value(); auto accepted = materials.Create(d); REQUIRE(accepted);
	CHECK_FALSE(recorded.Destroy(own.Value()));
	REQUIRE(materials.Destroy(accepted.Value())); REQUIRE(recorded.Destroy(own.Value()));
	d.texture = tb.Value(); CHECK_FALSE(materials.Create(d));
}

TEST_CASE("W44-008 failed material creation destruction and rollback preserve texture pins")
{
	TexturedMaterialsFixture f;
	auto ta = f.Texture(), tb = f.Texture(); REQUIRE(ta); REQUIRE(tb);
	MaterialDescriptor first; first.texture = ta.Value();
	f.storage.fail_create = true;
	CHECK_FALSE(f.materials.Create(first));
	CHECK(f.materials.LiveCount() == 0); CHECK(f.materials.UniqueCount() == 0);
	CHECK(f.textures.Info(ta.Value()).Value().native_pins == 0);
	f.storage.fail_create = false;
	auto material = f.materials.Create(first); REQUIRE(material);
	MaterialDescriptor replacement = first; replacement.texture = tb.Value();
	f.storage.fail_destroy_token = f.storage.materials.begin()->first;
	CHECK_FALSE(f.materials.Update(material.Value(), replacement));
	CHECK(f.materials.Info(material.Value()).Value().descriptor.texture == ta.Value());
	CHECK(f.materials.UniqueCount() == 1); CHECK(f.storage.materials.size() == 1);
	CHECK(f.textures.Info(ta.Value()).Value().native_pins == 1);
	CHECK(f.textures.Info(tb.Value()).Value().native_pins == 0);
	f.storage.fail_destroy_token = 0;
	f.storage.fail_destroy = true;
	CHECK_FALSE(f.materials.Destroy(material.Value()));
	CHECK(f.materials.Info(material.Value()));
	CHECK(f.textures.Info(ta.Value()).Value().native_pins == 1);
	CHECK_FALSE(f.materials.Update(material.Value(), replacement));
	CHECK(f.materials.Info(material.Value()).Value().descriptor.texture == ta.Value());
	CHECK(f.materials.LiveCount() == 1); CHECK(f.materials.UniqueCount() == 2);
	CHECK(f.storage.materials.size() == 2);
	CHECK(f.textures.Info(ta.Value()).Value().native_pins == 1);
	CHECK(f.textures.Info(tb.Value()).Value().native_pins == 1);
	CHECK_FALSE(f.textures.Destroy(ta.Value())); CHECK_FALSE(f.textures.Destroy(tb.Value()));
	f.materials.ReleaseAll(); // Failed teardown must retain the live material and orphan pins.
	CHECK(f.materials.Info(material.Value())); CHECK(f.materials.UniqueCount() == 2);
	CHECK(f.textures.Info(ta.Value()).Value().native_pins == 1);
	CHECK(f.textures.Info(tb.Value()).Value().native_pins == 1);
	f.storage.fail_destroy = false;
	f.materials.ReleaseAll();
	CHECK(f.materials.LiveCount() == 0); CHECK(f.materials.UniqueCount() == 0); CHECK(f.storage.materials.empty());
	CHECK(f.textures.Info(ta.Value()).Value().native_pins == 0);
	CHECK(f.textures.Info(tb.Value()).Value().native_pins == 0);
	REQUIRE(f.textures.ReleaseAll()); CHECK(f.storage.textures.empty());
}

TEST_CASE("W44-008 legacy material storage rejects textured upload without leaking its pin")
{
	struct LegacyStorage final : IMaterialStorage {
		Result<uint64_t> CreateNativeMaterial(const MaterialDescriptor &) override { return uint64_t{1}; }
		Status DestroyNativeMaterial(uint64_t) override { return Status::Ok(); }
	} legacy;
	TexturedMaterialsFixture f;
	MaterialResources materials(f.lifecycle, f.thread, &legacy, false, &f.textures);
	auto texture = f.Texture(); REQUIRE(texture);
	MaterialDescriptor d; d.texture = texture.Value();
	auto rejected = materials.Create(d); REQUIRE_FALSE(rejected);
	CHECK(rejected.GetError().Category() == ErrorCategory::Unsupported);
	CHECK(materials.LiveCount() == 0); CHECK(materials.UniqueCount() == 0);
	CHECK(f.textures.Info(texture.Value()).Value().native_pins == 0);
	REQUIRE(f.textures.Destroy(texture.Value()));
	auto untextured = materials.Create({}); REQUIRE(untextured); REQUIRE(materials.Destroy(untextured.Value()));
}

TEST_CASE("W44-008 material device invalidation releases CPU pins without native calls")
{
	TexturedMaterialsFixture f;
	auto texture = f.Texture(); REQUIRE(texture);
	MaterialDescriptor d; d.texture = texture.Value();
	auto material = f.materials.Create(d); REQUIRE(material);
	f.storage.fail_destroy = true;
	CHECK_FALSE(f.materials.Destroy(material.Value()));
	CHECK(f.textures.Info(texture.Value()).Value().native_pins == 1);
	f.lifecycle.Lost();
	f.storage.materials.clear(); f.storage.textures.clear(); // Confirmed scripted device teardown.
	const int destroys = f.storage.destroys;
	f.materials.InvalidateAfterDeviceTeardown();
	CHECK(f.materials.LiveCount() == 0); CHECK(f.materials.UniqueCount() == 0);
	CHECK(f.storage.destroys == destroys);
	CHECK_FALSE(f.textures.Unpin(texture.Value())); // Already released by material invalidation.
	f.textures.InvalidateAfterDeviceTeardown();
	CHECK(f.textures.LiveCount() == 0);
	f.lifecycle.Completed(LifecycleCall::Initialize);
	CHECK_FALSE(f.materials.Info(material.Value()));
}

namespace {
/* C2 uses resolved native tokens; the default indexed virtual must remain
 * Unsupported for C1 storage implementations. No GPU acceptance here. */
struct IndexedTextureStorage final : ITextureStorage {
	struct Upload { TextureDescriptor descriptor; bool dynamic; };
	uint64_t next = 100;
	bool fail_update = false;
	std::map<uint64_t, Upload> live;
	Result<uint64_t> CreateNativeTexture(const TextureDescriptor &d, bool dynamic) override
	{
		if (!ValidateTextureDescriptor(d)) return Error(ErrorCategory::InvalidData, "invalid C2 texture bytes");
		live.emplace(next, Upload{d, dynamic}); return next++;
	}
	Status UpdateNativeTexture(uint64_t token, const TextureDescriptor &d) override
	{
		if (fail_update) return Failure(ErrorCategory::DeviceLost, "injected indexed texture upload failure");
		auto found = live.find(token);
		if (found == live.end() || !ValidateTextureDescriptor(d)) return Failure(ErrorCategory::InvalidData, "unknown C2 texture or invalid bytes");
		auto &upload = found->second;
		if (!upload.dynamic || d.width != upload.descriptor.width || d.height != upload.descriptor.height || d.format != upload.descriptor.format) return Failure(ErrorCategory::Unsupported, "immutable C2 texture or changed layout");
		upload.descriptor = d; return Status::Ok();
	}
	Status DestroyNativeTexture(uint64_t token) override
	{
		return live.erase(token) == 1 ? Status::Ok() : Failure(ErrorCategory::InvalidData, "unknown C2 texture");
	}
};
struct IndexedMaterialStorage final : IMaterialStorage {
	uint64_t next = 300, fail_destroy_token = 0;
	int creates = 0, plain_creates = 0, textured_creates = 0, destroys = 0;
	bool fail_create = false, fail_destroy = false;
	std::map<uint64_t, std::array<uint64_t, 2>> live;
	Result<uint64_t> CreateNativeMaterial(const MaterialDescriptor &) override { ++plain_creates; return Error(ErrorCategory::Unsupported, "unexpected plain material"); }
	Result<uint64_t> CreateNativeTexturedMaterial(const MaterialDescriptor &, uint64_t) override { ++textured_creates; return Error(ErrorCategory::Unsupported, "unexpected C1 material"); }
	Result<uint64_t> CreateNativeIndexedMaterial(const MaterialDescriptor &, uint64_t index, uint64_t palette) override
	{
		++creates;
		if (fail_create) return Error(ErrorCategory::DeviceLost, "injected indexed create failure");
		live.emplace(next, std::array<uint64_t, 2>{index, palette});
		return next++;
	}
	Status DestroyNativeMaterial(uint64_t token) override
	{
		++destroys;
		if (fail_destroy || token == fail_destroy_token) return Failure(ErrorCategory::DeviceLost, "injected indexed destroy failure");
		return live.erase(token) == 1 ? Status::Ok() : Failure(ErrorCategory::InvalidData, "unknown indexed material");
	}
};
struct IndexedMaterialsFixture {
	LifecycleGuard lifecycle;
	RenderThreadGuard thread;
	IndexedTextureStorage texture_storage;
	TextureResources textures{lifecycle, thread, &texture_storage};
	IndexedMaterialStorage storage;
	MaterialResources materials{lifecycle, thread, &storage, false, &textures};
	IndexedMaterialsFixture() { thread.Claim(); lifecycle.Completed(LifecycleCall::Initialize); }
	Result<TextureHandle> Index() { return textures.Create({2, 1, TextureFormat::R8_UNorm, {0, 198}}, false); }
	Result<TextureHandle> Palette() { return textures.Create({256, 1, TextureFormat::RGBA8_sRGB, std::vector<uint8_t>(1024, 255)}, true); }
};
MaterialDescriptor IndexedDescriptor(TextureHandle index, TextureHandle palette)
{
	MaterialDescriptor d; d.texture = index; d.palette_texture = palette; return d;
}
}

TEST_CASE("W44-008 indexed materials separate LUT cache keys and pin each unique pair")
{
	IndexedMaterialsFixture f;
	auto index = f.Index(), palette = f.Palette(), next_palette = f.Palette(); REQUIRE(index); REQUIRE(palette); REQUIRE(next_palette);
	auto d = IndexedDescriptor(index.Value(), palette.Value());
	auto a = f.materials.Create(d), b = f.materials.Create(d); REQUIRE(a); REQUIRE(b);
	CHECK(f.storage.creates == 1); CHECK(f.storage.plain_creates == 0); CHECK(f.storage.textured_creates == 0);
	CHECK(f.materials.UniqueCount() == 1);
	CHECK(f.storage.live.begin()->second[0] == f.texture_storage.live.begin()->first);
	auto palette_upload = f.texture_storage.live.begin(); ++palette_upload;
	CHECK(f.storage.live.begin()->second[1] == palette_upload->first);
	CHECK(f.textures.Info(index.Value()).Value().native_pins == 1);
	CHECK(f.textures.Info(palette.Value()).Value().native_pins == 1);
	CHECK_FALSE(f.textures.Destroy(index.Value())); CHECK_FALSE(f.textures.Destroy(palette.Value()));
	d.palette_texture = next_palette.Value(); REQUIRE(f.materials.Update(a.Value(), d));
	CHECK(f.materials.UniqueCount() == 2); CHECK(f.storage.creates == 2);
	CHECK(f.materials.Info(b.Value()).Value().descriptor.palette_texture == palette.Value());
	CHECK(f.materials.Info(a.Value()).Value().descriptor.palette_texture == next_palette.Value());
	CHECK(f.textures.Info(index.Value()).Value().native_pins == 2);
	CHECK(f.textures.Info(next_palette.Value()).Value().native_pins == 1);
	auto changed = f.textures.Info(next_palette.Value()).Value().descriptor;
	changed.bytes[4] = 17; REQUIRE(f.textures.Update(next_palette.Value(), changed));
	const auto updated_material = f.materials.NativeTokenForSubmission(a.Value()); REQUIRE(updated_material);
	const auto updated_lut = f.storage.live.at(updated_material.Value())[1];
	CHECK(f.texture_storage.live.at(updated_lut).descriptor.bytes == changed.bytes);
	CHECK(palette_upload->second.descriptor.bytes[4] == 255);
	changed.bytes[4] = 99;
	CHECK(f.texture_storage.live.at(updated_lut).descriptor.bytes[4] == 17);
	CHECK(f.storage.creates == 2); CHECK(f.textures.Info(next_palette.Value()).Value().native_pins == 1);
	REQUIRE(f.materials.Destroy(b.Value()));
	CHECK(f.textures.Info(index.Value()).Value().native_pins == 1);
	CHECK(f.textures.Info(palette.Value()).Value().native_pins == 0);
	REQUIRE(f.materials.Destroy(a.Value())); REQUIRE(f.textures.ReleaseAll());
	CHECK(f.storage.live.empty()); CHECK(f.texture_storage.live.empty());
}

TEST_CASE("W44-008 indexed materials reject invalid pair layouts before native creation")
{
	IndexedMaterialsFixture f, foreign;
	auto index = f.Index(), palette = f.Palette(), foreign_index = foreign.Index(), foreign_palette = foreign.Palette();
	REQUIRE(index); REQUIRE(palette); REQUIRE(foreign_index); REQUIRE(foreign_palette);
	for (const auto &d : {IndexedDescriptor({}, palette.Value()), IndexedDescriptor(palette.Value(), palette.Value()),
			IndexedDescriptor(index.Value(), index.Value()), IndexedDescriptor(foreign_index.Value(), palette.Value()),
			IndexedDescriptor(index.Value(), foreign_palette.Value())}) CHECK_FALSE(f.materials.Create(d));
	for (const auto &bad : {TextureDescriptor{1, 256, TextureFormat::RGBA8_sRGB, std::vector<uint8_t>(1024, 255)},
			TextureDescriptor{128, 2, TextureFormat::RGBA8_sRGB, std::vector<uint8_t>(1024, 255)},
			TextureDescriptor{256, 1, TextureFormat::R8_UNorm, std::vector<uint8_t>(256, 255)}}) {
		auto texture = f.textures.Create(bad, false); REQUIRE(texture);
		CHECK_FALSE(f.materials.Create(IndexedDescriptor(index.Value(), texture.Value())));
		CHECK(f.textures.Info(texture.Value()).Value().native_pins == 0);
		REQUIRE(f.textures.Destroy(texture.Value()));
	}
	auto stale_index = f.Index(), stale_palette = f.Palette(); REQUIRE(stale_index); REQUIRE(stale_palette);
	REQUIRE(f.textures.Destroy(stale_index.Value())); REQUIRE(f.textures.Destroy(stale_palette.Value()));
	CHECK_FALSE(f.materials.Create(IndexedDescriptor(stale_index.Value(), palette.Value())));
	CHECK_FALSE(f.materials.Create(IndexedDescriptor(index.Value(), stale_palette.Value())));
	NullRenderBackend backend; REQUIRE(backend.Initialize({100, 100, 100, 100}));
	auto own = backend.Textures()->Create({2, 1, TextureFormat::R8_UNorm, {1, 2}}, false);
	auto lut = backend.Textures()->Create({256, 1, TextureFormat::RGBA8_sRGB, std::vector<uint8_t>(1024, 255)}, false);
	auto named = backend.CreateTexture("C2 named"); REQUIRE(own); REQUIRE(lut); REQUIRE(named);
	CHECK_FALSE(backend.Materials()->Create(IndexedDescriptor(own.Value(), named.Value())));
	CHECK_FALSE(backend.Materials()->Create(IndexedDescriptor(named.Value(), lut.Value())));
	REQUIRE(backend.Shutdown());
	CHECK(f.storage.creates == 0); CHECK(f.storage.textured_creates == 0);
	CHECK(f.materials.LiveCount() == 0); CHECK(f.materials.UniqueCount() == 0);
	CHECK(f.textures.Info(index.Value()).Value().native_pins == 0);
	CHECK(f.textures.Info(palette.Value()).Value().native_pins == 0);
	REQUIRE(f.textures.ReleaseAll()); REQUIRE(foreign.textures.ReleaseAll());
}

TEST_CASE("W44-008 indexed create failures unwind both pins and preserve C1 default Unsupported")
{
	IndexedMaterialsFixture f;
	auto index = f.Index(), palette = f.Palette(); REQUIRE(index); REQUIRE(palette);
	auto d = IndexedDescriptor(index.Value(), palette.Value());
	f.storage.fail_create = true; CHECK_FALSE(f.materials.Create(d));
	CHECK(f.storage.creates == 1); CHECK(f.materials.LiveCount() == 0); CHECK(f.materials.UniqueCount() == 0);
	CHECK(f.textures.Info(index.Value()).Value().native_pins == 0);
	CHECK(f.textures.Info(palette.Value()).Value().native_pins == 0);
	TexturedMaterialStorage legacy_storage;
	MaterialResources legacy(f.lifecycle, f.thread, &legacy_storage, false, &f.textures);
	auto unsupported = legacy.Create(d); REQUIRE_FALSE(unsupported);
	CHECK(unsupported.GetError().Category() == ErrorCategory::Unsupported);
	CHECK(legacy_storage.textured_creates == 0); CHECK(legacy_storage.plain_creates == 0);
	CHECK(f.textures.Info(index.Value()).Value().native_pins == 0);
	CHECK(f.textures.Info(palette.Value()).Value().native_pins == 0);
	MaterialResources no_owner(f.lifecycle, f.thread, &f.storage);
	CHECK_FALSE(no_owner.Create(d)); CHECK(f.storage.creates == 1);
	MaterialResources recorded(f.lifecycle, f.thread, nullptr, true, &f.textures);
	auto kept = recorded.Create(d); REQUIRE(kept);
	CHECK(f.textures.Info(index.Value()).Value().native_pins == 1);
	CHECK(f.textures.Info(palette.Value()).Value().native_pins == 1);
	REQUIRE(recorded.Destroy(kept.Value())); REQUIRE(f.textures.ReleaseAll());
}

TEST_CASE("W44-008 indexed failed replacement retains both old and rollback orphan pairs")
{
	IndexedMaterialsFixture f;
	auto index = f.Index(), palette = f.Palette(), next_palette = f.Palette(); REQUIRE(index); REQUIRE(palette); REQUIRE(next_palette);
	auto d = IndexedDescriptor(index.Value(), palette.Value());
	auto material = f.materials.Create(d); REQUIRE(material);
	const auto token = f.materials.NativeTokenForSubmission(material.Value()); REQUIRE(token);
	d.palette_texture = next_palette.Value();
	f.storage.fail_destroy_token = token.Value(); CHECK_FALSE(f.materials.Update(material.Value(), d));
	CHECK(f.materials.Info(material.Value()).Value().descriptor.palette_texture == palette.Value());
	CHECK(f.materials.UniqueCount() == 1); CHECK(f.storage.live.size() == 1);
	CHECK(f.textures.Info(index.Value()).Value().native_pins == 1);
	CHECK(f.textures.Info(next_palette.Value()).Value().native_pins == 0);
	f.storage.fail_destroy = true; CHECK_FALSE(f.materials.Update(material.Value(), d));
	CHECK(f.materials.LiveCount() == 1); CHECK(f.materials.UniqueCount() == 2); CHECK(f.storage.live.size() == 2);
	CHECK(f.materials.Info(material.Value()).Value().descriptor.palette_texture == palette.Value());
	CHECK(f.textures.Info(index.Value()).Value().native_pins == 2);
	CHECK(f.textures.Info(palette.Value()).Value().native_pins == 1);
	CHECK(f.textures.Info(next_palette.Value()).Value().native_pins == 1);
	CHECK_FALSE(f.materials.Destroy(material.Value()));
	f.lifecycle.Completed(LifecycleCall::Suspend); f.materials.ReleaseAll();
	CHECK(f.materials.LiveCount() == 1); CHECK(f.materials.UniqueCount() == 2);
	CHECK_FALSE(f.textures.ReleaseAll());
	f.storage.fail_destroy = false; f.storage.fail_destroy_token = 0; f.materials.ReleaseAll();
	CHECK(f.materials.LiveCount() == 0); CHECK(f.materials.UniqueCount() == 0); CHECK(f.storage.live.empty());
	REQUIRE(f.textures.ReleaseAll()); CHECK(f.texture_storage.live.empty());
}

TEST_CASE("W44-008 indexed device invalidation releases both CPU pins without native destruction")
{
	IndexedMaterialsFixture f;
	auto index = f.Index(), palette = f.Palette(); REQUIRE(index); REQUIRE(palette);
	auto material = f.materials.Create(IndexedDescriptor(index.Value(), palette.Value())); REQUIRE(material);
	f.storage.fail_destroy = true; CHECK_FALSE(f.materials.Destroy(material.Value()));
	f.lifecycle.Lost(); f.storage.live.clear(); f.texture_storage.live.clear(); // Confirmed scripted device teardown.
	const int destroys = f.storage.destroys;
	f.materials.InvalidateAfterDeviceTeardown();
	CHECK(f.materials.LiveCount() == 0); CHECK(f.materials.UniqueCount() == 0); CHECK(f.storage.destroys == destroys);
	CHECK_FALSE(f.textures.Unpin(index.Value())); CHECK_FALSE(f.textures.Unpin(palette.Value()));
	f.textures.InvalidateAfterDeviceTeardown(); CHECK(f.textures.LiveCount() == 0);
}

namespace {
auto PublicationInputs()
{
	World3D::Snapshot::PaletteSample sample; sample.source_epoch=41;
	for(size_t i=0;i<256;++i){sample.rgba[4*i]=uint8_t(i);sample.rgba[4*i+1]=uint8_t(255-i);sample.rgba[4*i+2]=uint8_t(i^0x5a);sample.rgba[4*i+3]=255;}
	sample.rgba[4*37+3]=128;
	World3D::Snapshot::PartPaletteContext context; context.key={World3D::RenderObjectCategory::Tile,17,9};context.part_ordinal=4;context.palette_id=791;
	context.draw_mode=World3D::Snapshot::IndexedDrawMode::ColourRemap;context.source_epoch=41;
	for(size_t i=0;i<256;++i)context.remap[i]=uint8_t(i);
	context.remap[198]=37;context.remap[17]=0;
	return std::pair{sample,context};
}
}

TEST_CASE("W44-008 indexed publication owns exact successful native receipts and prior coverage")
{
	IndexedMaterialsFixture f;auto [sample,context]=PublicationInputs();
	const auto lut=ResolveIndexedPalette(sample,context);REQUIRE(lut);
	auto index=f.Index(),palette=f.Palette();REQUIRE(index);REQUIRE(palette);
	TextureDescriptor upload{256,1,TextureFormat::RGBA8_sRGB,{lut.Value().rgba.begin(),lut.Value().rgba.end()}};REQUIRE(f.textures.Update(palette.Value(),upload));
	auto descriptor=IndexedDescriptor(index.Value(),palette.Value());descriptor.mode=MaterialMode::Cutout;descriptor.base_colour[3]=.5f;descriptor.alpha_cutoff=64.f/255;
	const auto material=f.materials.Create(descriptor);REQUIRE(material);
	const auto receipt=BuildIndexedMaterialPublication(f.materials,f.textures,material.Value(),sample,context,41);REQUIRE(receipt);const auto &value=receipt.Value();
	CHECK(value.material==material.Value());REQUIRE(value.native_material);CHECK(value.native_material==f.materials.NativeTokenForSubmission(material.Value()).Value());CHECK(value.native_material!=material.Value().Value());
	CHECK(value.context.key==context.key);CHECK(value.context.part_ordinal==4);CHECK(value.context.palette_id==791);CHECK(value.context.draw_mode==context.draw_mode);CHECK(value.context.remap==context.remap);
	CHECK(value.context.source_epoch==41);CHECK(value.context.remap_revision==0);REQUIRE(value.coverage);
	CHECK(value.coverage->indices.bytes==std::vector<uint8_t>{0,198});CHECK(value.coverage->lut.rgba==lut.Value().rgba);
	CHECK(value.coverage->lut.source_epoch==41);CHECK(value.coverage->lut.palette_revision==0);CHECK(value.coverage->lut.remap_revision==0);
	CHECK(value.coverage->opacity==.5f);CHECK(value.coverage->alpha_cutoff==64.f/255);
	CHECK(f.storage.creates==1);CHECK(f.texture_storage.next==102); // Receipt creates no native resources.
	CHECK_FALSE(IndexedCoverageVisible(*value.coverage,{.25f,.5f}).Value());CHECK(IndexedCoverageVisible(*value.coverage,{.75f,.5f}).Value());
	const auto native_pair=f.storage.live.at(value.native_material);CHECK(f.texture_storage.live.at(native_pair[0]).descriptor.bytes==value.coverage->indices.bytes);CHECK(f.texture_storage.live.at(native_pair[1]).descriptor.bytes==upload.bytes);
	const auto old=value.coverage;const auto old_remap=value.context.remap;
	sample.rgba[4*37+3]=0;sample.palette_revision=7;context.remap_revision=8;
	CHECK_FALSE(BuildIndexedMaterialPublication(f.materials,f.textures,material.Value(),sample,context,41)); // Metadata cannot claim bytes not uploaded yet.
	const auto next_lut=ResolveIndexedPalette(sample,context);REQUIRE(next_lut);upload.bytes.assign(next_lut.Value().rgba.begin(),next_lut.Value().rgba.end());REQUIRE(f.textures.Update(palette.Value(),upload));
	const auto newer=BuildIndexedMaterialPublication(f.materials,f.textures,material.Value(),sample,context,41);REQUIRE(newer);REQUIRE(newer.Value().coverage);
	CHECK(newer.Value().coverage->lut.palette_revision==7);CHECK(newer.Value().context.remap_revision==8);CHECK_FALSE(IndexedCoverageVisible(*newer.Value().coverage,{.75f,.5f}).Value());
	CHECK(IndexedCoverageVisible(*old,{.75f,.5f}).Value());CHECK(old->lut.rgba==lut.Value().rgba);CHECK(old->lut.palette_revision==0);
	context.remap[198]=0;sample.rgba.fill(0);CHECK(value.context.remap==old_remap);CHECK(old->lut.rgba==lut.Value().rgba);
	REQUIRE(f.materials.Destroy(material.Value()));REQUIRE(f.textures.ReleaseAll());CHECK(f.storage.live.empty());CHECK(f.texture_storage.live.empty());
	CHECK(IndexedCoverageVisible(*old,{.75f,.5f}).Value());CHECK_FALSE(IndexedCoverageVisible(*newer.Value().coverage,{.75f,.5f}).Value());
}

TEST_CASE("W44-008 indexed publication rejects unresolved epochs keys stale plain and record only materials")
{
	IndexedMaterialsFixture f;auto [sample,context]=PublicationInputs();const auto lut=ResolveIndexedPalette(sample,context);REQUIRE(lut);
	auto index=f.Index(),palette=f.Palette();REQUIRE(index);REQUIRE(palette);
	REQUIRE(f.textures.Update(palette.Value(),{256,1,TextureFormat::RGBA8_sRGB,{lut.Value().rgba.begin(),lut.Value().rgba.end()}}));
	const auto descriptor=IndexedDescriptor(index.Value(),palette.Value());const auto material=f.materials.Create(descriptor);REQUIRE(material);
	uint64_t expected=41;
	SECTION("expected zero"){expected=0;}
	SECTION("expected mismatch"){expected=42;}
	SECTION("sample zero"){sample.source_epoch=0;}
	SECTION("sample mismatch"){sample.source_epoch=42;}
	SECTION("context zero"){context.source_epoch=0;}
	SECTION("context mismatch"){context.source_epoch=42;}
	SECTION("invalid key"){context.key={};}
	SECTION("unsupported native mode"){context.draw_mode=World3D::Snapshot::IndexedDrawMode::Unsupported;}
	SECTION("changed ordinary remap byte"){context.remap[73]^=1;}
	SECTION("uploaded RGB differs despite unchanged alpha"){auto changed=f.textures.Info(palette.Value()).Value().descriptor;changed.bytes[4*73]^=1;REQUIRE(f.textures.Update(palette.Value(),changed));}
	SECTION("stale material"){REQUIRE(f.materials.Destroy(material.Value()));}
	SECTION("foreign material"){IndexedMaterialsFixture foreign;CHECK_FALSE(BuildIndexedMaterialPublication(foreign.materials,f.textures,material.Value(),sample,context,41));f.materials.ReleaseAll();REQUIRE(f.textures.ReleaseAll());return;}
	SECTION("record only indexed material"){MaterialResources recorded(f.lifecycle,f.thread,nullptr,true,&f.textures);const auto handle=recorded.Create(descriptor);REQUIRE(handle);CHECK_FALSE(BuildIndexedMaterialPublication(recorded,f.textures,handle.Value(),sample,context,41));REQUIRE(recorded.Destroy(handle.Value()));f.materials.ReleaseAll();REQUIRE(f.textures.ReleaseAll());return;}
	SECTION("plain native material"){TexturedMaterialsFixture plain;const auto handle=plain.materials.Create({});REQUIRE(handle);REQUIRE(plain.materials.NativeTokenForSubmission(handle.Value()));CHECK_FALSE(BuildIndexedMaterialPublication(plain.materials,plain.textures,handle.Value(),sample,context,41));REQUIRE(plain.materials.Destroy(handle.Value()));f.materials.ReleaseAll();REQUIRE(f.textures.ReleaseAll());return;}
	CHECK_FALSE(BuildIndexedMaterialPublication(f.materials,f.textures,material.Value(),sample,context,expected));
	f.materials.ReleaseAll();REQUIRE(f.textures.ReleaseAll());
}

TEST_CASE("W44-008 indexed publication follows successful uploads preserves failed receipts and admits owner thread")
{
	IndexedMaterialsFixture f;auto [sample,context]=PublicationInputs();const auto lut=ResolveIndexedPalette(sample,context);REQUIRE(lut);
	auto index=f.Index(),palette=f.Palette();REQUIRE(index);REQUIRE(palette);TextureDescriptor upload{256,1,TextureFormat::RGBA8_sRGB,{lut.Value().rgba.begin(),lut.Value().rgba.end()}};
	REQUIRE(f.textures.Update(palette.Value(),upload));const auto material=f.materials.Create(IndexedDescriptor(index.Value(),palette.Value()));REQUIRE(material);
	const auto first=BuildIndexedMaterialPublication(f.materials,f.textures,material.Value(),sample,context,41);REQUIRE(first);
	const auto before=f.textures.Info(palette.Value());REQUIRE(before);const auto native=f.storage.live.at(first.Value().native_material)[1];
	auto changed=upload;changed.bytes[4*198]^=1;f.texture_storage.fail_update=true;
	const auto failed=f.textures.Update(palette.Value(),changed);REQUIRE_FALSE(failed);CHECK(failed.GetError().Category()==ErrorCategory::DeviceLost);
	CHECK(f.textures.Info(palette.Value()).Value().descriptor.bytes==before.Value().descriptor.bytes);CHECK(f.texture_storage.live.at(native).descriptor.bytes==upload.bytes);
	REQUIRE(BuildIndexedMaterialPublication(f.materials,f.textures,material.Value(),sample,context,41));
	f.texture_storage.fail_update=false;REQUIRE(f.textures.Update(palette.Value(),changed));CHECK_FALSE(BuildIndexedMaterialPublication(f.materials,f.textures,material.Value(),sample,context,41));
	CHECK(first.Value().coverage->lut.rgba==lut.Value().rgba);REQUIRE(f.textures.Update(palette.Value(),upload));
	bool rejected=false;std::thread worker([&]{const auto result=BuildIndexedMaterialPublication(f.materials,f.textures,material.Value(),sample,context,41);rejected=!result && result.GetError().Category()==ErrorCategory::Internal;});worker.join();CHECK(rejected);
	REQUIRE(BuildIndexedMaterialPublication(f.materials,f.textures,material.Value(),sample,context,41));
	f.lifecycle.Completed(LifecycleCall::BeginFrame);CHECK_FALSE(BuildIndexedMaterialPublication(f.materials,f.textures,material.Value(),sample,context,41));f.lifecycle.Completed(LifecycleCall::EndFrame);
	REQUIRE(f.materials.Destroy(material.Value()));REQUIRE(f.textures.ReleaseAll());
}
