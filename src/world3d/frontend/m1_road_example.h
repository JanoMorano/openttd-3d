/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_M1_ROAD_EXAMPLE_H
#define WORLD3D_FRONTEND_M1_ROAD_EXAMPLE_H
#include "../backend/result.h"
namespace World3D::Frontend {
/** Original game-owner commands only. Returns their actual total execution cost. */
Backend::Result<int64_t> BuildM1RoadExample();
}
#endif
