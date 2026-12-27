#include "world3d_candidate_package.h"

#include "../../world3d/package_root.h"

#include <CommonCrypto/CommonDigest.h>

#include <array>
#include <charconv>
#include <fstream>
#include <set>

namespace World3D {
namespace {
constexpr size_t kMaxManifestBytes = 64u * 1024u;
constexpr size_t kMaxMediaBytes = 8u * 1024u * 1024u;
constexpr size_t kMinDiskCacheBytes = 64u;
constexpr size_t kMaxDiskCacheBytes = 4u * 1024u * 1024u;
constexpr std::string_view kCacheManifest = "Resources/World3D/hlms-cache-manifest-v1.txt";

bool DigestFile(const std::filesystem::path &file, size_t maximum, std::array<unsigned char, CC_SHA256_DIGEST_LENGTH> &digest)
{
	std::error_code error;
	if (std::filesystem::file_size(file, error) > maximum || error) return false;
	std::ifstream input(file, std::ios::binary);
	if (!input) return false;
	CC_SHA256_CTX hash;
	CC_SHA256_Init(&hash);
	std::array<char, 4096> bytes{};
	while (input.read(bytes.data(), bytes.size()) || input.gcount() != 0) CC_SHA256_Update(&hash, bytes.data(), static_cast<CC_LONG>(input.gcount()));
	if (!input.eof()) return false;
	CC_SHA256_Final(digest.data(), &hash);
	return true;
}

bool ParseHex(std::string_view text, std::array<unsigned char, CC_SHA256_DIGEST_LENGTH> &bytes)
{
	if (text.size() != bytes.size() * 2u) return false;
	auto digit = [](char value) -> int {
		if (value >= '0' && value <= '9') return value - '0';
		if (value >= 'a' && value <= 'f') return value - 'a' + 10;
		return -1;
	};
	for (size_t i = 0; i != bytes.size(); ++i) {
		const int high = digit(text[i * 2]);
		const int low = digit(text[i * 2 + 1]);
		if (high < 0 || low < 0) return false;
		bytes[i] = static_cast<unsigned char>((high << 4) | low);
	}
	return true;
}

bool ResolveFile(PackageRootResolver &root, std::string_view relative, std::filesystem::path &file, std::string &error)
{
	if (root.Resolve(relative, file, error)) return true;
	error = std::string(relative) + ": " + error;
	return false;
}

bool ResolveRendererPlugin(PackageRootResolver &root, std::filesystem::path &framework, std::string &error)
{
	constexpr std::string_view kRendererBinary = "Frameworks/RenderSystem_Metal.framework/Versions/3.0/RenderSystem_Metal";
	std::filesystem::path binary;
	if (!ResolveFile(root, kRendererBinary, binary, error)) return false;
	const std::filesystem::path version = binary.parent_path();
	const std::filesystem::path versions = version.parent_path();
	const std::filesystem::path candidate = versions.parent_path();
	std::error_code ec;
	if (binary.filename() != "RenderSystem_Metal" || version.filename() != "3.0" || versions.filename() != "Versions" ||
		candidate.filename() != "RenderSystem_Metal.framework" || std::filesystem::is_symlink(std::filesystem::symlink_status(candidate, ec)) || ec ||
		!std::filesystem::is_directory(candidate, ec) || ec) {
		error = "Frameworks/RenderSystem_Metal.framework: renderer framework layout rejected";
		return false;
	}
	framework = candidate;
	return true;
}

bool ReadLines(const std::filesystem::path &file, std::vector<std::string> &lines)
{
	std::error_code error;
	if (std::filesystem::file_size(file, error) > kMaxManifestBytes || error) return false;
	std::ifstream input(file, std::ios::binary);
	std::string line;
	if (!input) return false;
	while (std::getline(input, line)) lines.push_back(line);
	return !input.bad();
}

bool ParseCacheLine(std::string_view line, std::string_view expected_kind, std::string_view expected_profile, std::string &relative, uintmax_t &bytes, std::array<unsigned char, CC_SHA256_DIGEST_LENGTH> &digest)
{
	const size_t first = line.find(' ');
	const size_t second = first == std::string_view::npos ? first : line.find(' ', first + 1u);
	const size_t third = second == std::string_view::npos ? second : line.find(' ', second + 1u);
	if (first == std::string_view::npos || second == std::string_view::npos || third == std::string_view::npos || line.find(' ', third + 1u) != std::string_view::npos) return false;
	const std::string_view kind = line.substr(0, first);
	const std::string_view resource = line.substr(first + 1u, second - first - 1u);
	const std::string_view size = line.substr(second + 1u, third - second - 1u);
	const std::string_view hash = line.substr(third + 1u);
	const std::string expected = "Resources/World3D/hlmsDiskCache-" + std::string(expected_profile) + "-" + std::string(expected_kind) + "-v1.bin";
	if (kind != expected_kind || resource != expected || size.empty() || !ParseHex(hash, digest)) return false;
	uintmax_t parsed = 0;
	const auto parsed_result = std::from_chars(size.data(), size.data() + size.size(), parsed);
	if (parsed_result.ec != std::errc{} || parsed_result.ptr != size.data() + size.size() || std::to_string(parsed) != size) return false;
	relative.assign(resource.begin(), resource.end());
	bytes = parsed;
	return true;
}

bool ValidateCache(PackageRootResolver &root, std::string_view kind, std::string_view profile, std::string_view line, std::filesystem::path &result, std::string &error)
{
	std::string relative;
	uintmax_t expected_size = 0;
	std::array<unsigned char, CC_SHA256_DIGEST_LENGTH> expected{};
	std::array<unsigned char, CC_SHA256_DIGEST_LENGTH> actual{};
	if (!ParseCacheLine(line, kind, profile, relative, expected_size, expected)) {
		error = std::string(kCacheManifest) + ": " + std::string(kind) + " entry rejected";
		return false;
	}
	if (expected_size < kMinDiskCacheBytes || expected_size > kMaxDiskCacheBytes) {
		error = relative + ": cache size rejected";
		return false;
	}
	std::filesystem::path file;
	if (!ResolveFile(root, relative, file, error)) return false;
	std::error_code file_error;
	if (std::filesystem::file_size(file, file_error) != expected_size || file_error || !DigestFile(file, kMaxDiskCacheBytes, actual) || actual != expected) {
		error = relative + ": cache size or sha256 mismatch";
		return false;
	}
	result = std::move(file);
	return true;
}

bool ValidateMedia(PackageRootResolver &root, CandidatePackageClosure &closure, std::string &error)
{
	std::filesystem::path manifest;
	if (!ResolveFile(root, "Resources/World3D/hlms-manifest-v1.txt", manifest, error)) return false;
	std::vector<std::string> lines;
	if (!ReadLines(manifest, lines) || lines.size() < 2u || lines[0] != "W02-HLMS-MANIFEST 1" || lines[1] != "count 47") {
		error = "Resources/World3D/hlms-manifest-v1.txt: manifest header rejected";
		return false;
	}

	std::set<std::string> seen;
	uint32_t common = 0;
	uint32_t pbs = 0;
	uint32_t unlit = 0;
	for (size_t index = 2; index < lines.size(); ++index) {
		const std::string &line = lines[index];
		const size_t split = line.rfind(' ');
		std::array<unsigned char, CC_SHA256_DIGEST_LENGTH> expected{};
		std::array<unsigned char, CC_SHA256_DIGEST_LENGTH> actual{};
		if (line.empty() || split == std::string::npos || split == 0 || !ParseHex(std::string_view(line).substr(split + 1u), expected)) {
			error = "Resources/World3D/hlms-manifest-v1.txt: manifest entry rejected";
			return false;
		}
		const std::string resource = line.substr(0, split);
		if (!seen.insert(resource).second || resource.rfind("Hlms/", 0) != 0) {
			error = "Resources/World3D/hlms-manifest-v1.txt: duplicate or escaped media path";
			return false;
		}
		std::filesystem::path file;
		if (!ResolveFile(root, "Resources/Media/" + resource, file, error)) return false;
		if (!DigestFile(file, kMaxMediaBytes, actual) || actual != expected) {
			error = "Resources/Media/" + resource + ": sha256 mismatch or size rejected";
			return false;
		}
		closure.hlms_media.push_back(file);
		if (resource.rfind("Hlms/Common/", 0) == 0) ++common;
		else if (resource.rfind("Hlms/Pbs/", 0) == 0) ++pbs;
		else if (resource.rfind("Hlms/Unlit/", 0) == 0) ++unlit;
		else {
			error = "Resources/World3D/hlms-manifest-v1.txt: unknown media class";
			return false;
		}
	}
	if (seen.size() != 47u || common != 11u || pbs != 30u || unlit != 6u) {
		error = "Resources/World3D/hlms-manifest-v1.txt: required 11/30/6 media closure rejected";
		return false;
	}
	closure.hlms_media_root = closure.hlms_media.front().parent_path();
	while (!closure.hlms_media_root.empty() && closure.hlms_media_root.filename() != "Media") closure.hlms_media_root = closure.hlms_media_root.parent_path();
	if (closure.hlms_media_root.empty()) {
		error = "Resources/Media: derived media root rejected";
		return false;
	}
	return true;
}
}

bool ValidateCandidatePackage(std::string_view executable, std::string_view expected_profile, CandidatePackageClosure &result, std::string &error)
{
	result = {};
	error.clear();
	if (expected_profile != "debug" && expected_profile != "release") {
		error = "expected profile must be debug or release";
		return false;
	}

	CandidatePackageClosure closure;
	PackageRootResolver root;
	if (!PackageRootResolver::FromExecutable(executable, root, error)) return false;
	if (!ResolveFile(root, "PlugIns/world3d_candidate_bridge.dylib", closure.bridge_library, error)) return false;
	for (const char *relative : {"Frameworks/Ogre.framework/Versions/3.0/Ogre", "Frameworks/OgreHlmsPbs.framework/Versions/3.0/OgreHlmsPbs", "Frameworks/OgreHlmsUnlit.framework/Versions/3.0/OgreHlmsUnlit"}) {
		std::filesystem::path file;
		if (!ResolveFile(root, relative, file, error)) return false;
	}
	if (!ResolveRendererPlugin(root, closure.renderer_plugin, error)) return false;
	if (!ValidateMedia(root, closure, error)) return false;

	std::filesystem::path manifest;
	if (!ResolveFile(root, kCacheManifest, manifest, error)) return false;
	std::vector<std::string> lines;
	if (!ReadLines(manifest, lines) || lines.size() != 5u || lines[0] != "W02-HLMS-DISK-CACHE-MANIFEST 1" || lines[1] != std::string("profile ") + std::string(expected_profile) || lines[2] != "count 2") {
		error = std::string(kCacheManifest) + ": manifest header or length rejected";
		return false;
	}
	if (!ValidateCache(root, "pbs", expected_profile, lines[3], closure.pbs_disk_cache, error)) return false;
	if (!ValidateCache(root, "unlit", expected_profile, lines[4], closure.unlit_disk_cache, error)) return false;

	result = std::move(closure);
	return true;
}

} // namespace World3D
