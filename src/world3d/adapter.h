/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file adapter.h Read-only boundary between OpenTTD map state and World3D. */

#ifndef WORLD3D_ADAPTER_H
#define WORLD3D_ADAPTER_H

#include "model.h"

namespace World3D {

class TileSource {
public:
	virtual ~TileSource() = default;
	virtual uint32_t Width() const = 0;
	virtual uint32_t Height() const = 0;
	virtual TileSample Read(uint32_t x, uint32_t y) const = 0;
};

class OpenTTDMapAdapter final : public TileSource {
public:
	uint32_t Width() const override;
	uint32_t Height() const override;
	TileSample Read(uint32_t x, uint32_t y) const override;
	std::vector<MovingObjectSample> ReadMovingObjects() const;
};

} // namespace World3D

#endif /* WORLD3D_ADAPTER_H */
