/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file config.h Renderer configuration validated before any engine object exists (W04-004). */

#ifndef WORLD3D_BACKEND_CONFIG_H
#define WORLD3D_BACKEND_CONFIG_H

#include "result.h"

#include "../../core/format.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace World3D::Backend {

/**
 * Which backend the caller asks for. Auto is what the runtime uses: the
 * factory (W04-007) resolves it to the platform's supported backend, Metal on
 * the version 1.0 target. Naming one explicitly is for tests and for
 * diagnosing a machine; asking for one that was not built is an error, not a
 * silent fallback.
 */
enum class BackendApi : uint8_t {
	Auto, ///< Let the factory choose; the only value the runtime sets.
	Metal, ///< macOS/Metal, the version 1.0 target (ADR-007).
	Direct3D11, ///< Post-1.0 Windows target; reserved, not built for 1.0.
	OpenGL3Plus, ///< Post-1.0 Linux target; reserved, not built for 1.0.
	Null, ///< Headless test backend (W04-006); never chosen by Auto.
};

/** Stable identifier of an API, for logs, diagnostics and settings. */
constexpr std::string_view BackendApiName(BackendApi api)
{
	switch (api) {
		case BackendApi::Auto: return "auto";
		case BackendApi::Metal: return "metal";
		case BackendApi::Direct3D11: return "d3d11";
		case BackendApi::OpenGL3Plus: return "gl3plus";
		case BackendApi::Null: return "null";
	}
	return "auto";
}

/** How presentation is paced. Adaptive falls back to On where unsupported (W04-013). */
enum class VsyncMode : uint8_t {
	Off, ///< Present immediately; tearing is possible.
	On, ///< Present on the display's refresh.
	Adaptive, ///< Present on refresh, but tear rather than stall on a late frame.
};

/** Stable identifier of a vsync mode. */
constexpr std::string_view VsyncModeName(VsyncMode mode)
{
	switch (mode) {
		case VsyncMode::Off: return "off";
		case VsyncMode::On: return "on";
		case VsyncMode::Adaptive: return "adaptive";
	}
	return "on";
}

/** How much the renderer spends on optional quality; benchmarked in W26-017. */
enum class QualityPreset : uint8_t {
	Low, ///< Cheapest still-correct rendering.
	Default, ///< What a new installation runs.
	High, ///< For machines with headroom.
};

/** Stable identifier of a quality preset. */
constexpr std::string_view QualityPresetName(QualityPreset preset)
{
	switch (preset) {
		case QualityPreset::Low: return "low";
		case QualityPreset::Default: return "default";
		case QualityPreset::High: return "high";
	}
	return "default";
}

/** The MSAA sample counts a backend may be asked for. */
constexpr bool IsSupportedMsaaSampleCount(uint32_t samples)
{
	return samples == 0 || samples == 2 || samples == 4 || samples == 8;
}

/** The inclusive anisotropy range a backend may be asked for. */
constexpr uint32_t MINIMUM_ANISOTROPY = 1;
constexpr uint32_t MAXIMUM_ANISOTROPY = 16;

/**
 * Everything the caller decides before a backend exists. Every field defaults
 * to what a new installation runs, and Validate() rejects an impossible
 * combination before any engine object is created, so a bad setting can never
 * leave a half-built device behind.
 *
 * Changing a setting while the renderer runs is W04-013; this type is the
 * input to creation.
 */
struct RendererConfig {
	BackendApi api = BackendApi::Auto; ///< Resolved by the factory; section 3 fixes macOS/Metal as the 1.0 target.
	bool validation = false; ///< GPU API validation; a Debug-only hook (W03-004), off in a shipped build.
	VsyncMode vsync = VsyncMode::On; ///< Paced presentation, so an idle strategy view does not spin the GPU.
	uint32_t msaa_samples = 0; ///< Off by default: the quality preset raises it within the section 3 GPU memory budget.
	uint32_t anisotropy = 8; ///< The camera looks at the ground obliquely, where anisotropic filtering is what is actually visible.
	QualityPreset quality = QualityPreset::Default; ///< What a new installation runs.
	std::string resource_path; ///< Empty: the packaged media is found by the W03-008 locator. Non-empty overrides it for development.

	/**
	 * Whether this configuration may be used to create a backend. The checks
	 * are pure: they read no device and create nothing, so a caller can
	 * validate a settings screen without touching the GPU.
	 */
	Status Validate() const
	{
		if (!IsSupportedMsaaSampleCount(this->msaa_samples)) {
			return Failure(ErrorCategory::InvalidData, fmt::format("MSAA sample count {} is not one of 0, 2, 4 or 8", this->msaa_samples));
		}
		if (this->anisotropy < MINIMUM_ANISOTROPY || this->anisotropy > MAXIMUM_ANISOTROPY) {
			return Failure(ErrorCategory::InvalidData, fmt::format("anisotropy {} is outside {} to {}", this->anisotropy, MINIMUM_ANISOTROPY, MAXIMUM_ANISOTROPY));
		}
		switch (this->api) {
			case BackendApi::Auto:
			case BackendApi::Metal:
			case BackendApi::Direct3D11:
			case BackendApi::OpenGL3Plus:
			case BackendApi::Null: break;
			default: return Failure(ErrorCategory::InvalidData, "backend API is not a known value");
		}
		switch (this->vsync) {
			case VsyncMode::Off:
			case VsyncMode::On:
			case VsyncMode::Adaptive: break;
			default: return Failure(ErrorCategory::InvalidData, "vsync mode is not a known value");
		}
		switch (this->quality) {
			case QualityPreset::Low:
			case QualityPreset::Default:
			case QualityPreset::High: break;
			default: return Failure(ErrorCategory::InvalidData, "quality preset is not a known value");
		}
		return Status::Ok();
	}

	bool operator==(const RendererConfig &other) const = default;
};

}

#endif /* WORLD3D_BACKEND_CONFIG_H */
