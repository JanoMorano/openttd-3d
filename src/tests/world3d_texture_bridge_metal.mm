/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#import <Cocoa/Cocoa.h>
#include "../video/cocoa/world3d_candidate_bridge_api.h"
#include <array>
#include <cstdint>
#include <iostream>
#include <set>
#include <stdexcept>
#include <thread>

namespace {
void Require(bool ok, const char *message) { if (!ok) throw std::runtime_error(message); }
struct BridgeFixture {
	const W3DBridgeApiV1 *base;
	const W3DBridgeTextureApiV1 *textures;
	W3DBridgeHandle owner = 0;
	NSWindow *window;
	NSView *host;
	W3DBridgeConfig config{};
	char message[1024]{};
	W3DBridgeError error{reinterpret_cast<uintptr_t>(message), sizeof(message), 0};
	uint32_t category = 0;
	bool initialized = false;
	BridgeFixture(const W3DBridgeApiV1 *base, const W3DBridgeTextureApiV1 *textures, char **argv) : base(base), textures(textures)
	{
		window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,128,128) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
		window.releasedWhenClosed = NO;
		host = [[NSView alloc] initWithFrame:window.contentView.bounds]; window.contentView = host;
		const auto scale = window.backingScaleFactor;
		config = {sizeof(config), 1u, reinterpret_cast<uintptr_t>(host), {128,128},
			{static_cast<uint32_t>(128*scale), static_cast<uint32_t>(128*scale)}, 1u,
			reinterpret_cast<uintptr_t>(argv[1]), reinterpret_cast<uintptr_t>(argv[2]),
			reinterpret_cast<uintptr_t>(WORLD3D_TEXTURE_BRIDGE_TEST_PBS_CACHE), reinterpret_cast<uintptr_t>(WORLD3D_TEXTURE_BRIDGE_TEST_UNLIT_CACHE)};
	}
	~BridgeFixture()
	{
		if (owner) {
			if (initialized) base->shutdown(owner, config.generation, &error);
			base->destroy(owner);
		}
		[window close]; [host release]; [window release];
	}
	void Initialize(uint64_t generation)
	{
		if (!owner) Require(base->create(&owner, &error) == 0 && owner != 0, "bridge owner create");
		config.generation = generation;
		Require(base->initialise(owner, &config, &error) == 0, message);
		initialized = true;
	}
	uint64_t Count()
	{
		uint64_t count = UINT64_MAX; category = 99;
		Require(textures->texture_count(owner, config.generation, &count, &category, &error) == 0 && category == 0, "bridge texture count");
		return count;
	}
	void Shutdown()
	{
		Require(base->shutdown(owner, config.generation, &error) == 0, "bridge texture shutdown"); initialized = false;
		W3DBridgeCounts counts{};
		Require(base->get_counts(owner, &counts, &error) == 0, "bridge shutdown count query");
		std::cout << "shutdown_counts engine_root=" << counts.engine_root << " render_system=" << counts.render_system << " workspaces=" << counts.workspaces << " renderer_children=" << counts.renderer_children << " native_windows=" << counts.native_windows << " active=" << counts.active << "\n";
		Require(counts.engine_root == 0 && counts.render_system == 0 && counts.workspaces == 0 && counts.renderer_children == 0 && counts.active == 0 && counts.native_windows == 1, "bridge shutdown renderer counts and borrowed window");
		Require(window.contentView == host && host.window == window && host.subviews.count == 0, "bridge shutdown changed borrowed host or retained renderer child");
	}
	void Destroy(uint64_t token)
	{
		category = 99;
		Require(textures->destroy_texture(owner, config.generation, token, &category, &error) == 0 && category == 0, "bridge texture destruction");
	}
};
W3DBridgeTextureDescriptor Wire(uint64_t generation, uint32_t format, const void *bytes, size_t count)
{
	return {sizeof(W3DBridgeTextureDescriptor), 1u, generation, format == 0 ? 3u : 5u, format == 0 ? 2u : 3u, format, 0u,
		static_cast<uint64_t>(count), reinterpret_cast<uintptr_t>(bytes)};
}
uint64_t Create(BridgeFixture &f, const W3DBridgeTextureDescriptor &wire, uint32_t dynamic, std::set<uint64_t> &issued)
{
	uint64_t token = 0; f.category = 99;
	Require(f.textures->create_texture(f.owner, &wire, dynamic, &token, &f.category, &f.error) == 0 && token != 0 && f.category == 0, "bridge native texture allocation");
	Require(issued.insert(token).second, "native texture token reused across owners or epochs");
	return token;
}
void RoundTrip(const W3DBridgeApiV1 *base, const W3DBridgeTextureApiV1 *api, char **argv)
{
	BridgeFixture a(base, api, argv);
	a.Initialize(1);
	const auto *visual_api = World3DCandidateBridgeGetVisualApiV1(1u,sizeof(W3DBridgeVisualApiV1));
	Require(visual_api && visual_api->enable(a.owner,1u,&a.error)==0,"enable successful-upload visual shadows");
	Require(a.Count() == 0, "bridge initial texture baseline");
	std::array<uint8_t, 24> rgba{1,2,3,255,4,5,6,129,7,8,9,255,10,11,12,255,13,14,15,0,16,17,18,255};
	std::array<uint8_t, 15> indices{0,1,2,3,4,80,87,198,205,227,231,245,249,254,255};
	auto rgba_wire = Wire(1, 0, rgba.data(), rgba.size()), index_wire = Wire(1, 1, indices.data(), indices.size());
	std::set<uint64_t> issued;
	const auto rgba_dynamic = Create(a, rgba_wire, 1, issued), rgba_immutable = Create(a, rgba_wire, 0, issued);
	const auto index_dynamic = Create(a, index_wire, 1, issued), index_immutable = Create(a, index_wire, 0, issued);
	Require(a.Count() == 4, "four actual bridge texture allocations");
	rgba[0] = 77; indices[1] = 42;
	Require(api->update_texture(a.owner, rgba_dynamic, &rgba_wire, &a.category, &a.error) == 0 && a.category == 0, "dynamic RGBA bridge update");
	Require(api->update_texture(a.owner, index_dynamic, &index_wire, &a.category, &a.error) == 0 && a.category == 0, "dynamic R8 bridge update");
	Require(api->update_texture(a.owner, rgba_immutable, &rgba_wire, &a.category, &a.error) != 0 && a.category == 2, "immutable RGBA update rejected");
	Require(api->update_texture(a.owner, index_immutable, &index_wire, &a.category, &a.error) != 0 && a.category == 2, "immutable R8 update rejected");
	for (unsigned invalid = 0; invalid < 7; ++invalid) {
		auto bad = rgba_wire;
		switch (invalid) {
			case 0: --bad.byte_count; break;
			case 1: bad.format = 3; break;
			case 2: bad.pixels = 0; break;
			case 3: bad.width = 0; break;
			case 4: bad.reserved = 1; break;
			case 5: ++bad.size; break;
			case 6: bad.version = 2; break;
		}
		uint64_t rejected = 0;
		Require(api->create_texture(a.owner, &bad, 1, &rejected, &a.category, &a.error) != 0 && a.category == 5 && rejected == 0, "invalid texture wire accepted or published token");
		Require(api->update_texture(a.owner, rgba_dynamic, &bad, &a.category, &a.error) != 0 && a.category == 5, "invalid texture update wire accepted");
		Require(a.Count() == 4, "invalid operation changed allocation count");
	}
	uint64_t rejected = 0;
	Require(api->create_texture(a.owner, &rgba_wire, 2, &rejected, &a.category, &a.error) != 0 && a.category == 5 && rejected == 0, "invalid dynamic flag accepted");
	rejected = rgba_dynamic;
	Require(api->create_texture(a.owner, &rgba_wire, 1, &rejected, &a.category, &a.error) != 0 && a.category == 5 && rejected == rgba_dynamic, "nonzero output token accepted or overwritten");
	Require(api->create_texture(a.owner, &rgba_wire, 1, nullptr, &a.category, &a.error) != 0 && a.category == 5, "null output token accepted");
	auto changed_layout = rgba_wire; changed_layout.width = 2; changed_layout.height = 3;
	Require(api->update_texture(a.owner, rgba_dynamic, &changed_layout, &a.category, &a.error) != 0 && a.category == 2, "dynamic layout mutation accepted");
	int wrong_result = 0; uint32_t wrong_category = 0;
	std::thread wrong([&] { wrong_result = api->update_texture(a.owner, rgba_dynamic, &rgba_wire, &wrong_category, &a.error); }); wrong.join();
	Require(wrong_result != 0 && wrong_category == 6, "bridge wrong-thread texture update accepted");
	Require(a.Count() == 4, "rejected operations changed four-texture baseline");
	for (uint64_t token : {rgba_dynamic, rgba_immutable, index_dynamic, index_immutable}) a.Destroy(token);
	Require(a.Count() == 0, "initial bridge textures did not drain");
	const auto *indexed_api = World3DCandidateBridgeGetIndexedMaterialApiV1(1u, sizeof(W3DBridgeIndexedMaterialApiV1));
	Require(indexed_api && indexed_api->size == 16 && indexed_api->version == 1 && indexed_api->create_indexed_material, "indexed material optional API absent or invalid");
	Require(!World3DCandidateBridgeGetIndexedMaterialApiV1(2u, 0u) && !World3DCandidateBridgeGetIndexedMaterialApiV1(1u, 17u), "indexed material negotiation accepted incompatible ABI");
	const auto *materials = World3DCandidateBridgeGetMaterialApiV1(1u, sizeof(W3DBridgeMaterialApiV1));
	Require(materials && materials->destroy_material, "material destruction API absent");
	const auto *coverage_api=World3DCandidateBridgeGetIndexedCoverageApiV1(1u,sizeof(W3DBridgeIndexedCoverageApiV1));
	Require(coverage_api && coverage_api->size==16 && coverage_api->version==1 && coverage_api->publish_coverage,"indexed coverage optional API absent or invalid");
	Require(!World3DCandidateBridgeGetIndexedCoverageApiV1(2u,0u) && !World3DCandidateBridgeGetIndexedCoverageApiV1(1u,17u),"indexed coverage ABI negotiation accepted incompatible table");
	std::array<uint8_t, 1024> lut{};
	for (size_t i = 0; i < 256; ++i) { lut[i*4] = uint8_t(i); lut[i*4+3] = i ? 255 : 0; }
	W3DBridgeTextureDescriptor lut_wire{sizeof(lut_wire),1u,1u,256,1,0,0,lut.size(),reinterpret_cast<uintptr_t>(lut.data())};
	for (unsigned cycle = 0; cycle < 10; ++cycle) {
		const auto index_token = Create(a, index_wire, 0, issued), lut_token = Create(a, lut_wire, 1, issued);
		W3DBridgeIndexedMaterialDescriptor indexed{{88,1u,1u,UINT64_C(0x100000001),{1,1,1,1},1,0,.5f,1,6,0},UINT64_C(0x100000002),index_token,lut_token};
		uint64_t material_token = 0;
		Require(indexed_api->create_indexed_material(a.owner,&indexed,&material_token,&a.category,&a.error) == 0 && a.category == 0 && material_token, "transported actual indexed material create failed");
		W3DBridgeIndexedCoverageDescriptor coverage{48,1u,1u,material_token,8u,cycle,0u};
		Require(coverage_api->publish_coverage(a.owner,&coverage,&a.category,&a.error)==0 && a.category==0,"actual successful-upload coverage publication failed");
		for(unsigned invalid=0;invalid<6;++invalid) {
			auto bad=coverage;
			switch(invalid) {case 0:bad.size=47;break;case 1:bad.version=2;break;case 2:bad.generation=2;break;case 3:bad.material=0;break;case 4:bad.source_epoch=0;break;case 5:bad.source_epoch=7;break;}
			Require(coverage_api->publish_coverage(a.owner,&bad,&a.category,&a.error)!=0 && a.category==5,"malformed or stale coverage publication accepted");
		}
		int coverage_status=0;uint32_t coverage_category=0;
		std::thread wrong_coverage([&]{coverage_status=coverage_api->publish_coverage(a.owner,&coverage,&coverage_category,&a.error);});wrong_coverage.join();
		Require(coverage_status!=0 && coverage_category==6,"coverage publication wrong thread accepted");
		uint64_t wrong_output = 0; int wrong_status = 0; uint32_t wrong_material_category = 0;
		std::thread wrong_material([&] { wrong_status = indexed_api->create_indexed_material(a.owner,&indexed,&wrong_output,&wrong_material_category,&a.error); }); wrong_material.join();
		Require(wrong_status != 0 && wrong_material_category == 6 && !wrong_output, "indexed material wrong-thread create accepted");
		for (unsigned invalid = 0; invalid < 5; ++invalid) {
			auto bad = indexed;
			switch (invalid) {
				case 0: bad.index_native_token = 0; break;
				case 1: bad.palette_native_token = index_token; break;
				case 2: bad.palette_texture = 0; break;
				case 3: bad.material.generation = 2; break;
				case 4: bad.material.flags = 8; break;
			}
			uint64_t output = 0;
			Require(indexed_api->create_indexed_material(a.owner,&bad,&output,&a.category,&a.error) != 0 && a.category == 5 && !output, "invalid indexed pair or metadata accepted");
		}
		Require(materials->destroy_material(a.owner,1u,material_token,&a.category,&a.error) == 0 && a.category == 0, "indexed material destruction failed");
		Require(coverage_api->publish_coverage(a.owner,&coverage,&a.category,&a.error)!=0 && a.category==5,"destroyed indexed material coverage accepted");
		a.Destroy(index_token); a.Destroy(lut_token); Require(a.Count() == 0, "indexed pair cycle did not drain textures");
		uint64_t output = 0;
		Require(indexed_api->create_indexed_material(a.owner,&indexed,&output,&a.category,&a.error) != 0 && a.category == 5 && !output, "stale native indexed tokens accepted");
	}
	Require(api->destroy_texture(a.owner, 1, rgba_dynamic, &a.category, &a.error) != 0 && a.category == 5, "stale texture destroy accepted");
	Require(api->update_texture(a.owner, rgba_dynamic, &rgba_wire, &a.category, &a.error) != 0 && a.category == 5, "stale texture update accepted");
	for (unsigned cycle = 0; cycle < 10; ++cycle) {
		const auto old_rgba = Create(a, rgba_wire, 0, issued), old_index = Create(a, index_wire, 0, issued);
		Require(a.Count() == 2, "old texture pair allocation count");
		const auto new_rgba = Create(a, rgba_wire, 1, issued), new_index = Create(a, index_wire, 1, issued);
		Require(a.Count() == 4, "old/new texture pairs did not coexist");
		a.Destroy(old_rgba); a.Destroy(old_index); Require(a.Count() == 2, "replacement destroyed current pair");
		a.Destroy(new_rgba); a.Destroy(new_index); Require(a.Count() == 0, "replacement cycle failed to drain");
	}
	const auto leftover = Create(a, rgba_wire, 1, issued); Require(a.Count() == 1, "shutdown live texture fixture");
	a.Shutdown();
	{
		BridgeFixture b(base, api, argv); b.Initialize(1); Require(b.Count() == 0, "second owner inherited textures");
		const auto current = Create(b, index_wire, 1, issued); Require(b.Count() == 1, "second owner current texture");
		Require(api->destroy_texture(b.owner, 1, leftover, &b.category, &b.error) != 0 && b.category == 5, "foreign-owner texture destruction accepted");
		Require(api->update_texture(b.owner, leftover, &rgba_wire, &b.category, &b.error) != 0 && b.category == 5, "foreign-owner texture update accepted");
		Require(b.Count() == 1, "foreign-owner rejection lost current texture");
		Require(api->update_texture(b.owner, current, &index_wire, &b.category, &b.error) == 0 && b.category == 0, "foreign-owner rejection damaged current texture");
		b.Destroy(current); Require(b.Count() == 0, "second owner texture drain"); b.Shutdown();
	}
	a.Initialize(2); Require(a.Count() == 0, "new generation inherited textures");
	uint64_t old_count = UINT64_MAX;
	Require(api->texture_count(a.owner, 1, &old_count, &a.category, &a.error) != 0 && a.category == 5, "old generation count accepted");
	Require(api->destroy_texture(a.owner, 1, leftover, &a.category, &a.error) != 0 && a.category == 5, "old generation destroy accepted");
	rejected = 0;
	Require(api->create_texture(a.owner, &rgba_wire, 1, &rejected, &a.category, &a.error) != 0 && a.category == 5 && rejected == 0, "old generation upload accepted");
	rgba_wire.generation = 2;
	Require(api->update_texture(a.owner, leftover, &rgba_wire, &a.category, &a.error) != 0 && a.category == 5, "old token survived generation replacement");
	Create(a, rgba_wire, 1, issued); Require(a.Count() == 1, "second shutdown live texture fixture"); a.Shutdown();
	std::cout << "PASS production_texture_abi=1 formats=RGBA8_sRGB,R8_UNorm dynamic_updates=2 replace_drain_cycles=10 owner_generation_rejection=1 unique_native_tokens=" << issued.size() << " shutdown_renderer_state_counts=0 borrowed_host_window=1 renderer_owned=0 pixel_readback=NOT_CLAIMED world_shader_gui=NOT_VERIFIED\n";
}
}

int main(int argc, char **argv)
{
	@autoreleasepool {
		try {
			Require(argc == 3, "args: renderer framework bundle directory, HLMS media directory");
			Require(World3DCandidateBridgeGetIndexedMaterialApiV1(1u, sizeof(W3DBridgeIndexedMaterialApiV1)) != nullptr, "optional indexed material bridge API absent");
			Require(World3DCandidateBridgeGetIndexedCoverageApiV1(1u,sizeof(W3DBridgeIndexedCoverageApiV1))!=nullptr,"optional indexed coverage bridge API absent");
			const auto *api = World3DCandidateBridgeGetTextureApiV1(1u, sizeof(W3DBridgeTextureApiV1));
			Require(api != nullptr, "optional texture bridge API absent"); // First runtime RED: no Cocoa/GPU initialization.
			Require(sizeof(W3DBridgeTextureApiV1) == 40 && sizeof(W3DBridgeTextureDescriptor) == 48 && api->size == sizeof(*api) && api->version == 1 && api->create_texture && api->update_texture && api->destroy_texture && api->texture_count, "texture ABI layout/table");
			Require(World3DCandidateBridgeGetTextureApiV1(2u, 0u) == nullptr && World3DCandidateBridgeGetTextureApiV1(1u, sizeof(*api)+1u) == nullptr, "texture ABI version/size negotiation");
			const auto *base = World3DCandidateBridgeGetApiV1(1u, sizeof(W3DBridgeApiV1)); Require(base != nullptr, "base bridge API absent");
			[NSApplication sharedApplication];
			RoundTrip(base, api, argv); return 0;
		} catch (const std::exception &e) { std::cerr << "FAIL " << e.what() << "\n"; return 1; }
	}
}
