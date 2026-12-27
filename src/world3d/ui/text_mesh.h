/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_UI_TEXT_MESH_H
#define WORLD3D_UI_TEXT_MESH_H
#include "../scene/mesh_descriptor.h"
#include "../backend/result.h"
#include "../../strings_type.h"
#include <thread>
#include <string>
#include <string_view>
enum class FontSize : uint8_t;
namespace World3D::UI {
struct GlyphCoverage {
	uint32_t glyph_id = 0;
	uint8_t font_size = 0;
	std::string font_name;
	int32_t source_index = 0, left = 0, right = 0, top = 0;
	uint32_t advance = 0;
	int16_t x_offset = 0, y_offset = 0;
	uint16_t width = 0, height = 0;
	std::vector<uint8_t> alpha;
};
struct TextRun {
	std::string text;
	uint32_t width = 0, height = 0;
	std::vector<GlyphCoverage> glyphs;
};
/** Construct/call on original game/UI owner. Only the owned returned values cross threads. */
class NativeTextSource {
public:
	Backend::Result<TextRun> Copy(std::string_view, FontSize) const;
	Backend::Result<TextRun> Localized(StringID, FontSize) const;
private:
	const std::thread::id owner = std::this_thread::get_id();
};
struct VoxelText {
	float width = 0, height = 0; ///< Logical advances, not occupied ink extents.
	std::optional<Scene::MeshDescriptor> mesh; ///< Whitespace/empty text can have no geometry.
};
Backend::Result<VoxelText> BuildTextMesh(const TextRun &, float pixel_size, float depth,
	std::array<float, 4> linear_colour = {1, 1, 1, 1});
}
#endif
