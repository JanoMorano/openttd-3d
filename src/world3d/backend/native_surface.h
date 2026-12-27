/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file native_surface.h Renderer-neutral descriptor of the window surface a backend presents to (W04-003). */

#ifndef WORLD3D_BACKEND_NATIVE_SURFACE_H
#define WORLD3D_BACKEND_NATIVE_SURFACE_H

#include "backend.h"

#include <cstdint>
#include <string_view>
#include <type_traits>

namespace World3D::Backend {

/**
 * Which windowing system and GPU API the handle belongs to. Version 1.0 builds
 * and ships MacOSMetal only (ADR-007); the other two name the post-1.0 port
 * targets of section 3 so that a descriptor crossing the facade is never
 * ambiguous about what its handle is.
 */
enum class SurfacePlatform : uint8_t {
	MacOSMetal, ///< Handle is an NSView the Cocoa driver owns; the backend attaches a CAMetalLayer to it.
	WindowsD3D11, ///< Post-1.0: handle is an HWND.
	LinuxOpenGL, ///< Post-1.0: handle is an SDL-owned X11 or Wayland window.
};

/** Stable identifier of a platform, for logs and diagnostics. */
constexpr std::string_view SurfacePlatformName(SurfacePlatform platform)
{
	switch (platform) {
		case SurfacePlatform::MacOSMetal: return "macos-metal";
		case SurfacePlatform::WindowsD3D11: return "windows-d3d11";
		case SurfacePlatform::LinuxOpenGL: return "linux-opengl";
	}
	return "macos-metal";
}

/**
 * The surface a backend presents to, described without naming a single
 * platform type: the handle is opaque and the sizes are plain integers, so
 * this header compiles with no platform SDK on the include path.
 *
 * **No ownership transfers with the handle.** The windowing system created the
 * view or window and will destroy it; a NativeSurface only points at it, for
 * as long as the caller says it is valid. Destroying, copying or discarding a
 * descriptor releases nothing, which the trivial destructor below makes
 * structural rather than a promise in prose. A backend must therefore never
 * retain the handle past Shutdown, and the caller must not destroy the window
 * before shutting the backend down.
 *
 * The handle's actual type follows `platform`: an NSView* on MacOSMetal, and
 * the post-1.0 equivalents elsewhere. Only the platform adapter (W04-010)
 * casts it; nothing in the neutral layer dereferences it.
 */
struct NativeSurface {
	void *handle = nullptr; ///< Borrowed native view/window; never owned, never freed here.
	SurfacePlatform platform = SurfacePlatform::MacOSMetal; ///< What `handle` actually is.
	SurfaceExtent extent{}; ///< Logical and drawable size of the surface.
	float scale = 1.0f; ///< Backing scale factor: drawable units per logical unit.

	/**
	 * Whether the descriptor can be presented to: a handle, a usable extent,
	 * and a scale that agrees with that extent to within one pixel. Both sizes
	 * are whole pixels rounded from what the windowing system reported, so a
	 * fractional view bound can legitimately leave them one apart (W04-010);
	 * a descriptor assembled from two different moments, which is the usual
	 * shape of a resize race, is out by far more than that.
	 */
	bool IsValid() const
	{
		if (this->handle == nullptr || !this->extent.IsValid() || !(this->scale >= 1.0f) || !(this->scale <= 8.0f)) return false;
		const float expected_width = static_cast<float>(this->extent.logical_width) * this->scale;
		const float expected_height = static_cast<float>(this->extent.logical_height) * this->scale;
		const float width_difference = static_cast<float>(this->extent.drawable_width) - expected_width;
		const float height_difference = static_cast<float>(this->extent.drawable_height) - expected_height;
		constexpr float tolerance = 1.001f; /* One rounded pixel, plus float slack. */
		return width_difference > -tolerance && width_difference < tolerance && height_difference > -tolerance && height_difference < tolerance;
	}

	bool operator==(const NativeSurface &other) const = default;
};

/* The descriptor owns nothing: it is trivially copyable and its destructor
 * releases no resource. Both are part of the contract, not an accident. */
static_assert(std::is_trivially_destructible_v<NativeSurface>, "a NativeSurface must release nothing when it is destroyed");
static_assert(std::is_trivially_copyable_v<NativeSurface>, "a NativeSurface must be copyable without transferring ownership");

}

#endif /* WORLD3D_BACKEND_NATIVE_SURFACE_H */
