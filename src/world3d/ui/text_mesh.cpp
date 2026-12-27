/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "text_mesh.h"
#include "../../gfx_layout.h"
#include "../../strings_func.h"
#include "../../blitter/32bpp_simple.hpp"
#include "../../core/string_consumer.hpp"
#include <set>
namespace World3D::UI {
Backend::Result<TextRun> NativeTextSource::Copy(std::string_view text, FontSize size) const
{
	if (this->owner != std::this_thread::get_id()) return Backend::Error(Backend::ErrorCategory::Internal, "font/string capture requires its native game/UI owner");
	if (size >= FontSize::End || text.size() > 4096 || text.find('\0') != std::string_view::npos) return Backend::Error(Backend::ErrorCategory::InvalidData, "native text size/font/NUL invalid");
	StringConsumer utf8(text);
	while (utf8.AnyBytesLeft()) if (!utf8.TryReadUtf8()) return Backend::Error(Backend::ErrorCategory::InvalidData, "native text UTF8 invalid");
	auto *selected = BlitterFactory::GetCurrentBlitter();
	if (selected == nullptr || selected->GetName() != "32bpp-simple" || FontCache::Get(size) == nullptr)
		return Backend::Error(Backend::ErrorCategory::MissingResource, "native text requires initialized font data and 32bpp-simple source encoding");
	auto *blitter = static_cast<Blitter_32bppSimple *>(selected);
	TextRun result; result.text = text; Layouter layout(result.text, INT32_MAX, size);
	const auto bounds = layout.GetBounds(); result.width = bounds.width; result.height = bounds.height;
	if (result.width > 16384 || result.height > 16384) return Backend::Error(Backend::ErrorCategory::InvalidData, "native text layout exceeds M1 bounds");
	int32_t line_top = 0; size_t bytes = 0;
	for (const auto *line : layout) {
		for (size_t r = 0; r < line->CountRuns(); ++r) {
			const auto &run = line->GetVisualRun(r); auto *font = &run.GetFont().GetFontCache();
			const auto ids = run.GetGlyphs(); const auto positions = run.GetPositions();
			const auto mapping = run.GetGlyphToCharMap();
			if (ids.size() != positions.size() || ids.size() != mapping.size() || result.glyphs.size() + ids.size() > 1024)
				return Backend::Error(Backend::ErrorCategory::InvalidData, "native text glyph count/positions invalid");
			for (size_t i = 0; i < ids.size(); ++i) {
				GlyphCoverage glyph; glyph.glyph_id = ids[i]; glyph.font_size = static_cast<uint8_t>(font->GetSize());
				glyph.font_name = font->GetFontName(); glyph.source_index = mapping[i];
				glyph.left = positions[i].left; glyph.right = positions[i].right; glyph.top = positions[i].top + line_top;
				if (ids[i] != 0xFFFF) {
					const auto *sprite = font->GetGlyph(ids[i]);
					if (sprite == nullptr || sprite->width > 256 || sprite->height > 256)
						return Backend::Error(Backend::ErrorCategory::MissingResource, "native glyph source absent or outside bound");
					glyph.width = sprite->width; glyph.height = sprite->height;
					glyph.x_offset = sprite->x_offs; glyph.y_offset = sprite->y_offs;
					glyph.alpha = blitter->CopyFontFaceAlpha(*sprite); glyph.advance = font->GetGlyphWidth(ids[i]);
					bytes += glyph.alpha.size();
					if (bytes > 1024 * 1024) return Backend::Error(Backend::ErrorCategory::InvalidData, "native text coverage exceeds M1 bound");
				}
				result.glyphs.push_back(std::move(glyph));
			}
		}
		line_top += line->GetLeading();
	}
	return result;
}
Backend::Result<TextRun> NativeTextSource::Localized(StringID id, FontSize size) const
{
	if (this->owner != std::this_thread::get_id()) return Backend::Error(Backend::ErrorCategory::Internal, "localized text requires its native game/UI owner");
	if (id == INVALID_STRING_ID) return Backend::Error(Backend::ErrorCategory::InvalidData, "invalid native label ID");
	return this->Copy(GetString(id), size);
}
Backend::Result<VoxelText> BuildTextMesh(const TextRun &run, float pixel_size, float depth, std::array<float, 4> colour)
{
	const auto invalid = [] { return Backend::Error(Backend::ErrorCategory::InvalidData, "copied glyph coverage/text mesh bound invalid"); };
	if (!std::isfinite(pixel_size) || pixel_size <= 0 || pixel_size > 16 || !std::isfinite(depth) || depth <= 0 || depth > 64 ||
		run.width > 16384 || run.height > 16384 || run.glyphs.size() > 1024) return invalid();
	for (float value : colour) if (!std::isfinite(value) || value < 0 || value > 1) return invalid();
	if (colour[3] != 1) return invalid();
	std::set<std::pair<int32_t, int32_t>> occupied; size_t total_bytes = 0;
	for (const auto &g : run.glyphs) {
		if (g.width > 256 || g.height > 256 || g.alpha.size() != size_t(g.width) * g.height || g.advance > 65535) return invalid();
		for (int32_t value : {g.left, g.right, g.top}) if (value < -32768 || value > 32767) return invalid();
		total_bytes += g.alpha.size(); if (total_bytes > 1024 * 1024) return invalid();
		for (int32_t y = 0; y < g.height; ++y) for (int32_t x = 0; x < g.width; ++x) {
			if (g.alpha[size_t(y) * g.width + x] != 0) occupied.emplace(g.left + g.x_offset + x, g.top + g.y_offset + y);
			if (occupied.size() > 65536) return invalid();
		}
	}
	VoxelText result{run.width * pixel_size, run.height * pixel_size, {}};
	if (occupied.empty()) return result;
	struct Face { Vec3 normal; int dx, dy; std::array<Vec3, 4> corners; };
	static constexpr std::array<Face, 6> faces{{
		{{1, 0, 0}, 1, 0, {{{1, 0, 0}, {1, 1, 0}, {1, 1, 1}, {1, 0, 1}}}},
		{{-1, 0, 0}, -1, 0, {{{0, 0, 1}, {0, 1, 1}, {0, 1, 0}, {0, 0, 0}}}},
		{{0, 1, 0}, 0, -1, {{{0, 1, 1}, {1, 1, 1}, {1, 1, 0}, {0, 1, 0}}}},
		{{0, -1, 0}, 0, 1, {{{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}}}},
		{{0, 0, 1}, 0, 0, {{{1, 0, 1}, {1, 1, 1}, {0, 1, 1}, {0, 0, 1}}}},
		{{0, 0, -1}, 0, 0, {{{0, 0, 0}, {0, 1, 0}, {1, 1, 0}, {1, 0, 0}}}},
	}};
	Scene::MeshDescriptor mesh;
	for (const auto &[x, y] : occupied) for (const auto &face : faces) {
		if (face.normal.z == 0 && occupied.contains({x + face.dx, y + face.dy})) continue;
		const uint32_t first = mesh.positions.size();
		const float shade = face.normal.z > 0 ? 1 : face.normal.z < 0 ? 0.5f : 0.7f;
		for (const auto &corner : face.corners) {
			const Vec3 point{(x + corner.x) * pixel_size, (int32_t(run.height) - y - 1 + corner.y) * pixel_size, corner.z * depth};
			if (mesh.positions.empty()) mesh.bounds = {point, point};
			mesh.bounds.min = {std::min(mesh.bounds.min.x, point.x), std::min(mesh.bounds.min.y, point.y), std::min(mesh.bounds.min.z, point.z)};
			mesh.bounds.max = {std::max(mesh.bounds.max.x, point.x), std::max(mesh.bounds.max.y, point.y), std::max(mesh.bounds.max.z, point.z)};
			mesh.positions.push_back(point); mesh.normals.push_back(face.normal); mesh.uv0.push_back({0, 0});
			mesh.colours.push_back({colour[0] * shade, colour[1] * shade, colour[2] * shade, 1}); mesh.company_mask.push_back(0);
		}
		mesh.indices.insert(mesh.indices.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
	}
	if (!Scene::ValidateMeshDescriptor(mesh)) return invalid();
	result.mesh = std::move(mesh); return result;
}
}
