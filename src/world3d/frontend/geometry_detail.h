/* OpenTTD-3D, GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_GEOMETRY_DETAIL_H
#define WORLD3D_FRONTEND_GEOMETRY_DETAIL_H
#include "../math/types.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <set>
#include <utility>
namespace World3D::Frontend {
/** Client geometry only; independent of texture, GUI and simulation quality. */
inline constexpr std::array<unsigned,4> GeometryPercent{33,50,75,100};
inline constexpr unsigned GeometryBudget(unsigned ultra,uint8_t quality,uint8_t lod=0) {
	return std::max(12u,ultra*GeometryPercent[std::min<unsigned>(quality,3)]/100/(1u<<std::min<unsigned>(lod,2)));
}
struct GeometryView {
	std::optional<Vec3> camera;
	uint8_t forced_lod=0;
	std::optional<std::set<std::pair<uint32_t,uint32_t>>> scenery_chunks; ///< Missing selects all scenery; an empty set selects none.
	std::optional<Mat4> object_view_projection; ///< ZeroToOne clip depth; missing preserves unrestricted object admission.
	double admission_margin=0; ///< Clip-volume fraction admitted beyond the exact view so small camera motion reuses the built set.
	uint8_t Lod(uint32_t x,uint32_t y) const {
		if(!this->camera)return std::min<uint8_t>(this->forced_lod,2);
		const auto &p=*this->camera;
		// Snap the camera to the band so motion inside it keeps every chunk on the same level.
		const double step=this->admission_margin>0?48*this->admission_margin:0;
		const auto snap=[step](float value){return step>0?std::round(value/step)*step:double(value);};
		const double d=std::hypot(snap(p.x)-(x/16*16+8),snap(p.y),snap(p.z)-(y/16*16+8));
		return d<48?0:d<96?1:2;
	}
};
}
#endif
