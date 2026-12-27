/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_VS1_PREVIEW_H
#define WORLD3D_LANDSCAPE_VS1_PREVIEW_H
#include <cstdint>
namespace World3D::Landscape {
struct VS1PreviewMap {
	uint32_t width=0,height=0,seed=0;
	uint64_t towns=0;
	bool normal=false,voxel=false,temperate=false,networked=false;
};
class VS1PreviewState {
public:
	void Request() { this->requested=true; }
	bool Enter(const VS1PreviewMap &map) {
		this->active=this->requested && map.normal && map.voxel && map.temperate && !map.networked && map.width==512 && map.height==512 && map.seed==202512 && map.towns==0;
		return this->active;
	}
	void Leave() { this->active=false; }
	bool Active() const { return this->active; }
private:
	bool requested=false,active=false;
};
inline VS1PreviewState vs1_preview;
}
#endif
