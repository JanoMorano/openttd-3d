/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_BACKEND_FRAME_FENCE_H
#define WORLD3D_BACKEND_FRAME_FENCE_H
#include "result.h"
#include <cstdint>
namespace World3D::Backend {
struct FrameProgress { uint64_t submitted=0,completed=0; };
class IFrameFence {
public:
	virtual ~IFrameFence() = default;
	virtual Result<FrameProgress> Progress() = 0;
	virtual Status WaitIdle() = 0;
};
}
#endif
