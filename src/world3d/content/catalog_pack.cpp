/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file catalog_pack.cpp Reader of the compiled catalog models. */
#include "catalog_pack.h"
#include "../../3rdparty/nlohmann/json.hpp"
#include <algorithm>
#include <bit>
#include <charconv>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace World3D::Content {
static_assert(std::endian::native == std::endian::little);

static uint64_t PayloadDigest(std::string_view bytes)
{
	uint64_t value = 14695981039346656037ULL;
	for (size_t at = 0; at < bytes.size(); at += 8) {
		uint64_t word = 0;
		std::memcpy(&word, bytes.data() + at, std::min<size_t>(8, bytes.size() - at));
		value = (value ^ word) * 1099511628211ULL;
	}
	return value;
}

Backend::Result<std::shared_ptr<const CatalogPack>> ReadCatalogPack(std::string_view bytes)
{
	try {
		const auto need = [](bool okay) { if (!okay) throw std::invalid_argument("invalid catalog pack"); };
		need(bytes.size() > 16 && bytes.starts_with("W3DCAT01"));
		uint32_t header = 0;
		std::memcpy(&header, bytes.data() + 8, sizeof(header));
		need(header <= 16 * 1024 * 1024 && header <= bytes.size() - 16);
		const auto json = nlohmann::json::parse(bytes.substr(16, header));
		const auto payload = bytes.substr(16 + header);
		const auto integer = [&](const nlohmann::json &value, uint64_t max) {
			need(value.is_number_unsigned() && value.get<uint64_t>() <= max);
			return uint32_t(value.get<uint64_t>());
		};
		need(json.at("schema") == 2);
		const size_t vertices = integer(json.at("vertex_count"), payload.size() / sizeof(CatalogVertex));
		const size_t indices = integer(json.at("index_count"), payload.size() / sizeof(uint16_t)), index_size = (indices + 1) / 2 * 4;
		auto pack = std::make_shared<CatalogPack>();
		pack->indices.format = Scene::TextureFormat::R8_UNorm;
		pack->indices.width = integer(json.at("atlas").at("width"), 16384);
		pack->indices.height = integer(json.at("atlas").at("height"), 16384);
		const size_t texels = size_t(pack->indices.width) * pack->indices.height;
		need(texels != 0 && vertices * sizeof(CatalogVertex) + index_size + texels == payload.size());
		const auto &digest = json.at("payload_fnv64").get_ref<const std::string &>();
		const auto parsed = std::from_chars(digest.data(), digest.data() + digest.size(), pack->digest, 16);
		need(digest.size() == 16 && parsed.ec == std::errc{} && parsed.ptr == digest.data() + digest.size() && pack->digest == PayloadDigest(payload));
		pack->vertices.resize(vertices); std::memcpy(pack->vertices.data(), payload.data(), vertices * sizeof(CatalogVertex));
		const char *index_bytes = payload.data() + vertices * sizeof(CatalogVertex), *texel_bytes = index_bytes + index_size;
		pack->triangles.resize(indices); std::memcpy(pack->triangles.data(), index_bytes, indices * sizeof(uint16_t));
		pack->indices.bytes.assign(texel_bytes, texel_bytes + texels);
		const auto unit = [](float value) { return value >= 0 && value <= 1; };
		for (const auto &v : pack->vertices) need(IsFinite(v.position) && unit(v.uv[0]) && unit(v.uv[1]));
		pack->white = json.at("atlas").at("white").get<std::array<float, 2>>();
		need(unit(pack->white[0]) && unit(pack->white[1]));

		const auto &models = json.at("models");
		need(models.is_array() && !models.empty());
		for (const auto &row : models) {
			const auto &id = row.at("id").get_ref<const std::string &>();
			const size_t first = integer(row.at("first_vertex"), vertices), count = integer(row.at("vertex_count"), vertices - first);
			const auto mesh = [&](const char *name) {
				const auto &range = row.at(name);
				const size_t begin = integer(range.at("first_index"), indices), length = integer(range.at("index_count"), indices - begin);
				need(length % 3 == 0);
				CatalogMesh out{std::span(pack->vertices).subspan(first, count), std::span(pack->triangles).subspan(begin, length), {}};
				for (const auto &index : out.indices) {
					need(index < count);
					const auto at = out.vertices[index].position;
					if (&index == out.indices.data()) out.bounds = {at, at};
					out.bounds.min = {std::min(out.bounds.min.x, at.x), std::min(out.bounds.min.y, at.y), std::min(out.bounds.min.z, at.z)};
					out.bounds.max = {std::max(out.bounds.max.x, at.x), std::max(out.bounds.max.y, at.y), std::max(out.bounds.max.z, at.z)};
				}
				return out;
			};
			if (id.starts_with("rail-depot-")) {
				// The gate is lower than the trains and the wire of the game, so the walls between the plinth and the roof are taller.
				constexpr float PLINTH = .1f, GATE = .3f, TALLER = .16f;
				for (auto &v : std::span(pack->vertices).subspan(first, count)) v.position.y += TALLER * std::clamp((v.position.y - PLINTH) / (GATE - PLINTH), 0.f, 1.f);
			}
			const CatalogModel model{mesh("body"), mesh("ground"), mesh("track"), mesh("legs")};
			need(!id.empty() && pack->models.emplace(id, model).second);
		}
		for (const auto &[state, id] : json.at("states").items()) {
			const auto at = pack->models.find(id.get_ref<const std::string &>());
			need(at != pack->models.end());
			pack->states.emplace(state, &at->second);
		}
		pack->recoloured.resize(175 * 4);
		for (const auto &cell : json.at("recoloured")) pack->recoloured[integer(cell, pack->recoloured.size() - 1)] = true;
		return std::shared_ptr<const CatalogPack>(std::move(pack));
	} catch (const std::exception &e) {
		return Backend::Error(Backend::ErrorCategory::InvalidData, e.what());
	}
}

Backend::Result<Scene::TextureDescriptor> ReadCatalogPictures(const std::filesystem::path &path, uint32_t skipped_steps)
{
	const auto fail = [] { return Backend::Error(Backend::ErrorCategory::InvalidData, "invalid catalog pictures"); };
	struct Header { char magic[8]; uint32_t width, height, steps, zero; uint64_t digest; } header;
	static_assert(sizeof(header) == 32);
	std::ifstream file(path, std::ios::binary);
	if (!file.read(reinterpret_cast<char *>(&header), sizeof(header)) || std::string_view(header.magic, 8) != "W3DTEX01" || header.zero != 0 || header.steps <= skipped_steps) return fail();
	const size_t all = Scene::CompressedTextureBytes(header.width, header.height, header.steps);
	const size_t skipped = skipped_steps == 0 ? 0 : Scene::CompressedTextureBytes(header.width, header.height, skipped_steps);
	std::error_code error;
	if (all == 0 || std::filesystem::file_size(path, error) != sizeof(header) + all || error) return fail();
	Scene::TextureDescriptor out{header.width >> skipped_steps, header.height >> skipped_steps, Scene::TextureFormat::BC3_sRGB, std::vector<uint8_t>(all - skipped), header.steps - skipped_steps};
	file.seekg(std::streamoff(sizeof(header) + skipped));
	if (!file.read(reinterpret_cast<char *>(out.bytes.data()), std::streamsize(out.bytes.size())) || !Scene::ValidateTextureDescriptor(out)) return fail();
	if (skipped == 0 && PayloadDigest({reinterpret_cast<const char *>(out.bytes.data()), out.bytes.size()}) != header.digest) return fail();
	return out;
}

} // namespace World3D::Content
