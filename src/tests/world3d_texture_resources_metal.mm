/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#import <Cocoa/Cocoa.h>
#include <CommonCrypto/CommonDigest.h>
#include "../video/cocoa/world3d_ogre_texture_resources.h"
#include "OgreAbiUtils.h"
#include "OgreRoot.h"
#include "OgreRenderSystem.h"
#include "OgreWindow.h"
#include "OgreTextureGpu.h"
#include "OgreTextureGpuManager.h"
#include "OgreImage2.h"
#include "OgreTextureBox.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
#include <thread>
#include <vector>

using namespace World3D::Backend;
using namespace World3D::Scene;
namespace {
/* Native storage component only: no world, material/shader, semantic, GUI or
 * focus/input acceptance. Provider API is World3DOgreTextureResources(Root&),
 * ITextureStorage overrides, FindNativeTexture(uint64_t)->TextureGpu*,
 * LiveCount()->size_t and Clear()->Status. No failure-injection API is added.
 */
void Require(bool ok, const char *message) { if (!ok) throw std::runtime_error(message); }
std::vector<uint8_t> ReadBytes(const std::filesystem::path &path)
{
	std::ifstream file(path, std::ios::binary | std::ios::ate);
	Require(bool(file), "source file unavailable");
	const std::streamoff length = file.tellg();
	Require(length > 0 && length <= 8 * 1024 * 1024, "source file size rejected");
	std::vector<uint8_t> bytes(static_cast<size_t>(length));
	file.seekg(0); file.read(reinterpret_cast<char *>(bytes.data()), length);
	Require(bool(file), "source file read failed");
	return bytes;
}
std::string Sha256(const std::vector<uint8_t> &bytes)
{
	std::array<unsigned char, CC_SHA256_DIGEST_LENGTH> digest{};
	CC_SHA256(bytes.data(), static_cast<CC_LONG>(bytes.size()), digest.data());
	std::string result;
	constexpr char hex[] = "0123456789abcdef";
	for (auto byte : digest) { result += hex[byte >> 4]; result += hex[byte & 15]; }
	return result;
}
std::array<TextureDescriptor, 4> LoadAtlas(const std::filesystem::path &directory)
{
	const auto bytes = ReadBytes(directory / "source-manifest.json");
	Require(Sha256(bytes) == "7916e35f9aba5ed6ee6bd1ee6b32ac6838bc3f9aa4dfdb1826fe163088b64612", "137-patch source manifest identity");
	NSError *error = nil;
	id decoded = [NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:bytes.data() length:bytes.size()] options:0 error:&error];
	Require([decoded isKindOfClass:[NSDictionary class]] && error == nil, "source manifest JSON");
	NSDictionary *manifest = decoded, *atlas = manifest[@"atlas"];
	Require([manifest[@"schema_version"] unsignedIntValue] == 1 && [manifest[@"patches"] count] == 137, "source manifest schema/patch count");
	Require([atlas[@"width"] unsignedIntValue] == 1024 && [atlas[@"height"] unsignedIntValue] == 32 && [atlas[@"gutter"] unsignedIntValue] == 1, "source atlas dimensions/gutter");
	NSArray *planes = atlas[@"planes"];
	Require(planes.count == 4, "source plane count");
	const std::array<const char *, 4> names{"base.rgba8", "base.coverage.r8", "base.palette-index.r8", "base.palette-class.r8"};
	std::array<TextureDescriptor, 4> result;
	for (size_t i = 0; i < result.size(); ++i) {
		NSDictionary *plane = planes[i];
		Require([plane[@"file"] isEqualToString:[NSString stringWithUTF8String:names[i]]], "source plane filename");
		Require([plane[@"format"] isEqualToString:(i == 0 ? @"RGBA8_SRGB" : @"R8_UNORM")], "source plane format");
		result[i] = {1024, 32, i == 0 ? TextureFormat::RGBA8_sRGB : TextureFormat::R8_UNorm, ReadBytes(directory / names[i])};
		Require(result[i].bytes.size() == [plane[@"bytes"] unsignedLongLongValue] && ValidateTextureDescriptor(result[i]), "source plane tight size");
		Require(Sha256(result[i].bytes) == std::string([plane[@"sha256"] UTF8String]), "source plane hash");
	}
	return result;
}
Ogre::PixelFormatGpu Format(TextureFormat format)
{
	return format == TextureFormat::RGBA8_sRGB ? Ogre::PFG_RGBA8_UNORM_SRGB : Ogre::PFG_R8_UNORM;
}
Ogre::IdString OwnedKey(Ogre::Root &root, Ogre::TextureGpu *texture)
{
	Require(texture != nullptr, "owned texture pointer missing before manager lookup");
	for (const auto &entry : root.getRenderSystem()->getTextureGpuManager()->getEntries()) if (entry.second.texture == texture) return entry.first;
	throw std::runtime_error("owned native texture is absent from OGRE manager");
}
void RequireRemoved(Ogre::Root &root, const std::vector<Ogre::IdString> &keys)
{
	const auto &entries = root.getRenderSystem()->getTextureGpuManager()->getEntries();
	for (const auto &key : keys) Require(entries.find(key) == entries.end(), "owned native texture manager entry survived destruction");
}
std::vector<uint8_t> Readback(Ogre::Root &root, World3DOgreTextureResources &storage, uint64_t token, const TextureDescriptor &expected)
{
	auto *texture = storage.FindNativeTexture(token); Require(texture != nullptr, "owned native texture lookup");
	Require(texture->getWidth() == expected.width && texture->getHeight() == expected.height && texture->getPixelFormat() == Format(expected.format), "actual GPU dimensions/format");
	Require(texture->getNumMipmaps() == 1 && texture->getTextureType() == Ogre::TextureTypes::Type2D, "actual GPU mip/type");
	for (int i = 0; i < 4; ++i) Require(root.renderOneFrame(), "component frame failed");
	Ogre::Image2 image; image.convertFromTexture(texture, 0, 0);
	const auto box = image.getData(0);
	const size_t channels = expected.format == TextureFormat::RGBA8_sRGB ? 4 : 1;
	Require(box.width == expected.width && box.height == expected.height && box.bytesPerPixel == channels && image.getPixelFormat() == Format(expected.format), "actual readback layout/format");
	std::vector<uint8_t> bytes(expected.bytes.size());
	for (size_t y = 0; y < expected.height; ++y) std::memcpy(bytes.data() + y * expected.width * channels, box.at(0, y, 0), expected.width * channels);
	return bytes;
}
uint64_t Create(World3DOgreTextureResources &storage, const TextureDescriptor &descriptor, bool dynamic, std::set<uint64_t> &issued)
{
	auto source = descriptor;
	const auto created = storage.CreateNativeTexture(source, dynamic);
	Require(bool(created) && created.Value() != 0, "native texture allocation");
	Require(issued.insert(created.Value()).second, "native token reused across owners or epochs");
	std::fill(source.bytes.begin(), source.bytes.end(), 42); // Caller storage is no longer the oracle.
	return created.Value();
}
void CheckForeignAndThread(Ogre::Root &root, const TextureDescriptor &source, std::set<uint64_t> &issued)
{
	World3DOgreTextureResources a(root), b(root);
	const auto ha = Create(a, source, true, issued), hb = Create(b, source, false, issued);
	const std::vector<Ogre::IdString> keys{OwnedKey(root, a.FindNativeTexture(ha)), OwnedKey(root, b.FindNativeTexture(hb))};
	Require(a.FindNativeTexture(hb) == nullptr && b.FindNativeTexture(ha) == nullptr, "foreign native token lookup");
	const auto foreign = b.DestroyNativeTexture(ha);
	Require(!foreign && foreign.GetError().Category() == ErrorCategory::InvalidData && b.LiveCount() == 1, "foreign native destroy mutated owner");
	Require(!b.UpdateNativeTexture(ha, source), "foreign native update accepted");
	auto changed = source; changed.bytes.front() = 17; changed.bytes.back() = 211;
	Require(bool(a.UpdateNativeTexture(ha, changed)) && Readback(root, a, ha, changed) == changed.bytes, "dynamic sRGB texture update");
	Status clear, destroy, update;
	bool rejected_create = false, rejected_lookup = false;
	std::thread worker([&] {
		clear = a.Clear(); destroy = a.DestroyNativeTexture(ha); update = a.UpdateNativeTexture(ha, source);
		rejected_create = !a.CreateNativeTexture(source, false); rejected_lookup = a.FindNativeTexture(ha) == nullptr;
	});
	worker.join();
	Require(!clear && clear.GetError().Category() == ErrorCategory::Internal && !destroy && !update && rejected_create && rejected_lookup, "native owner-thread admission");
	Require(a.LiveCount() == 1 && b.LiveCount() == 1, "failed thread Clear discarded ownership");
	Require(Readback(root, a, ha, changed) == changed.bytes, "failed Clear changed GPU bytes");
	Require(bool(a.Clear()) && bool(b.Clear()) && a.LiveCount() == 0 && b.LiveCount() == 0, "foreign-owner fixture cleanup");
	RequireRemoved(root, keys);
	Require(a.FindNativeTexture(ha) == nullptr && b.FindNativeTexture(hb) == nullptr, "cleared native lookup survived");
}
void CheckCycles(Ogre::Root &root, const std::array<TextureDescriptor, 4> &atlas, std::set<uint64_t> &issued)
{
	const TextureDescriptor rgba{3, 3, TextureFormat::RGBA8_sRGB, {
		1,2,3,4, 17,31,47,63, 80,96,112,128,
		129,130,131,132, 143,159,175,191, 207,223,239,255,
		0,227,228,229, 230,231,198,205, 254,0,255,127}};
	const TextureDescriptor indexed{7, 3, TextureFormat::R8_UNorm, {
		0,1,2,80,87,198,205, 227,228,229,230,231,254,255, 255,254,205,198,87,80,0}};
	for (int cycle = 0; cycle < 10; ++cycle) {
		World3DOgreTextureResources storage(root);
		Require(storage.LiveCount() == 0, "native cycle initial count");
		std::vector<uint64_t> tokens;
		for (const auto &plane : atlas) {
			const auto token = Create(storage, plane, false, issued); tokens.push_back(token);
			Require(Readback(root, storage, token, plane) == plane.bytes, "137-patch atlas GPU bytes differ");
		}
		const auto immutable = Create(storage, rgba, false, issued), dynamic = Create(storage, indexed, true, issued);
		Require(Readback(root, storage, immutable, rgba) == rgba.bytes && Readback(root, storage, dynamic, indexed) == indexed.bytes, "ragged-row upload/readback");
		const auto immutable_update = storage.UpdateNativeTexture(immutable, rgba);
		Require(!immutable_update && immutable_update.GetError().Category() == ErrorCategory::Unsupported, "immutable native texture update accepted");
		auto invalid = indexed; invalid.width = 3; invalid.height = 7;
		Require(!storage.UpdateNativeTexture(dynamic, invalid), "dynamic dimensions changed");
		invalid = {7, 3, TextureFormat::RGBA8_sRGB, std::vector<uint8_t>(84, 1)};
		Require(!storage.UpdateNativeTexture(dynamic, invalid), "dynamic native format changed");
		invalid = indexed; invalid.bytes.pop_back();
		Require(!storage.UpdateNativeTexture(dynamic, invalid) && !storage.CreateNativeTexture(invalid, false), "invalid tight native bytes accepted");
		invalid = indexed; invalid.format = static_cast<TextureFormat>(255);
		Require(!storage.CreateNativeTexture(invalid, false), "invalid native format accepted");
		invalid = indexed; invalid.width = 0;
		Require(!storage.CreateNativeTexture(invalid, false), "zero native width accepted");
		Require(storage.LiveCount() == 6 && Readback(root, storage, dynamic, indexed) == indexed.bytes, "invalid calls changed GPU ownership/data");
		auto changed = indexed; changed.bytes[0] = 254; changed.bytes[6] = 42; changed.bytes[20] = 17;
		const auto expected = changed;
		Require(bool(storage.UpdateNativeTexture(dynamic, changed)), "native dynamic upload failed");
		std::fill(changed.bytes.begin(), changed.bytes.end(), 11);
		Require(Readback(root, storage, dynamic, expected) == expected.bytes, "native dynamic update borrowed bytes or retained old pixels");
		const auto replacement = Create(storage, rgba, false, issued);
		Require(storage.LiveCount() == 7, "replacement must coexist before old destruction");
		const auto immutable_key = OwnedKey(root, storage.FindNativeTexture(immutable));
		Require(bool(storage.DestroyNativeTexture(immutable)) && storage.LiveCount() == 6, "native replacement destroy");
		RequireRemoved(root, {immutable_key});
		const auto stale = storage.DestroyNativeTexture(immutable);
		Require(!stale && stale.GetError().Category() == ErrorCategory::InvalidData && storage.FindNativeTexture(immutable) == nullptr, "stale native token accepted");
		Require(Readback(root, storage, replacement, rgba) == rgba.bytes, "replacement GPU bytes differ");
		tokens.push_back(immutable); tokens.push_back(dynamic); tokens.push_back(replacement);
		std::vector<Ogre::IdString> keys;
		for (auto token : tokens) if (auto *texture = storage.FindNativeTexture(token)) keys.push_back(OwnedKey(root, texture));
		Require(keys.size() == storage.LiveCount(), "cycle owned manager-key coverage");
		Require(bool(storage.Clear()) && storage.LiveCount() == 0, "native cycle Clear leaked owned textures");
		RequireRemoved(root, keys);
		for (auto token : tokens) Require(storage.FindNativeTexture(token) == nullptr, "cleared cycle token survived");
		Require(bool(storage.Clear()) && storage.LiveCount() == 0, "empty Clear is not idempotent");
		std::cout << "PASS cycle=" << cycle + 1 << " atlas_planes=4 atlas_bytes=229376 ragged_rgba=3x3 ragged_r8=7x3 final_owned=0 manager_owned_keys_absent=1\n";
	}
}
}
int main(int argc, char **argv)
{
	@autoreleasepool {
		NSWindow *context_window = nil;
		int result = 1;
		try {
			Require(argc == 4, "args: Metal plugin, verified137-patch atlas directory, existing output directory");
			const auto atlas = LoadAtlas(argv[2]);
			const std::filesystem::path output(argv[3]);
			Require(std::filesystem::is_directory(output), "output directory must already exist");
			[NSApplication sharedApplication];
			{
				const auto cookie = Ogre::generateAbiCookie();
				Ogre::Root root(&cookie, "", "", (output / "texture-metal-ogre.log").string());
				root.loadPlugin(argv[1], false, nullptr);
				auto *renderer = root.getRenderSystemByName("Metal Rendering Subsystem");
				Require(renderer != nullptr, "Metal unavailable"); root.setRenderSystem(renderer); root.initialise(false);
				Ogre::NameValuePairList params; params["hidden"] = "true"; params["gamma"] = "No";
				auto *context = root.createRenderWindow("W44-008 hidden texture component", 64, 64, false, &params);
				const void *view = nullptr; context->getCustomAttribute("UIView", &view);
				context_window = [reinterpret_cast<NSView *>(const_cast<void *>(view)).window retain];
				context_window.releasedWhenClosed = NO;
				std::set<uint64_t> issued;
				CheckForeignAndThread(root, atlas[0], issued);
				CheckCycles(root, atlas, issued);
				root.shutdown();
				std::cout << "PASS texture_component_only=1 manifest=7916e35f9aba5ed6ee6bd1ee6b32ac6838bc3f9aa4dfdb1826fe163088b64612 patches=137 cycles=10 unique_native_tokens=" << issued.size()
					<< " failed_clear=owner_thread_rejection native_failure_injection=not_available shader_gui_world_acceptance=NOT_TESTED\n";
			}
			result = 0;
		} catch (const std::exception &e) { std::cerr << "FAIL " << e.what() << "\n"; }
		[context_window close]; context_window.contentView = nil; [context_window release];
		return result;
	}
}
