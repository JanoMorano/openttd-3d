/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_capture_controller.cpp Tests for pointer capture ownership (W05-013). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/capture_controller.h"

#include <array>
#include <string>

#include "../safeguards.h"

using World3D::Backend::CaptureOwner;
using World3D::Backend::CaptureOwnerName;
using World3D::Backend::CaptureRelease;
using World3D::Backend::CaptureReleaseName;
using World3D::Backend::ErrorCategory;
using World3D::Backend::PointerCaptureController;
using World3D::Backend::Status;

namespace {

constexpr std::array<CaptureOwner, 3> CLAIMANTS{CaptureOwner::Gui, CaptureOwner::Camera, CaptureOwner::WorldTool};
constexpr std::array<CaptureRelease, 4> REASONS{CaptureRelease::Finished, CaptureRelease::Escape, CaptureRelease::FocusLost, CaptureRelease::ModeExit};

struct Lcg {
	uint64_t state;
	uint32_t Next(uint32_t bound)
	{
		this->state = this->state * 6364136223846793005ull + 1442695040888963407ull;
		return static_cast<uint32_t>((this->state >> 33) % bound);
	}
};

}

TEST_CASE("W05-013 one owner at a time, and the refusal names both sides")
{
	PointerCaptureController capture;
	CHECK_FALSE(capture.IsHeld());
	CHECK(capture.Owner() == CaptureOwner::None);
	CHECK(capture.IsConsistent());

	REQUIRE(capture.Acquire(CaptureOwner::Camera));
	CHECK(capture.IsHeld());
	CHECK(capture.Owner() == CaptureOwner::Camera);

	for (CaptureOwner other : CLAIMANTS) {
		const Status status = capture.Acquire(other);
		INFO(std::string(CaptureOwnerName(other)) << " against the camera");
		REQUIRE_FALSE(status);
		CHECK(status.GetError().Category() == ErrorCategory::Internal);
		CHECK(status.GetError().Message().find("camera") != std::string::npos);
		CHECK(capture.Owner() == CaptureOwner::Camera);
	}

	/* Even the holder cannot take it twice: a second drag from the same owner
	 * is a defect, not a nesting. */
	REQUIRE_FALSE(capture.Acquire(CaptureOwner::Camera));

	/* Nobody is not an owner. */
	const Status nobody = capture.Acquire(CaptureOwner::None);
	REQUIRE_FALSE(nobody);
	CHECK(nobody.GetError().Category() == ErrorCategory::InvalidData);

	REQUIRE(capture.Release(CaptureOwner::Camera, CaptureRelease::Finished));
	CHECK_FALSE(capture.IsHeld());
	CHECK(capture.IsConsistent());
}

TEST_CASE("W05-013 only the owner ends its own drag")
{
	PointerCaptureController capture;
	REQUIRE(capture.Acquire(CaptureOwner::Gui));

	const Status wrong = capture.Release(CaptureOwner::WorldTool, CaptureRelease::Finished);
	REQUIRE_FALSE(wrong);
	CHECK(wrong.GetError().Message().find("gui") != std::string::npos);
	CHECK(capture.Owner() == CaptureOwner::Gui);

	/* Releasing what nobody holds is refused rather than ignored. */
	PointerCaptureController empty;
	REQUIRE_FALSE(empty.Release(CaptureOwner::Gui, CaptureRelease::Finished));
	CHECK(empty.Rejected() == 1);

	REQUIRE(capture.Release(CaptureOwner::Gui, CaptureRelease::Finished));
}

TEST_CASE("W05-013 escape, focus loss and leaving the mode end any capture")
{
	for (CaptureOwner owner : CLAIMANTS) {
		{
			PointerCaptureController capture;
			REQUIRE(capture.Acquire(owner));
			capture.Escape();
			INFO(std::string(CaptureOwnerName(owner)));
			CHECK_FALSE(capture.IsHeld());
			CHECK(capture.LastRelease() == CaptureRelease::Escape);
		}
		{
			PointerCaptureController capture;
			REQUIRE(capture.Acquire(owner));
			capture.FocusLost();
			CHECK_FALSE(capture.IsHeld());
			CHECK(capture.LastRelease() == CaptureRelease::FocusLost);
		}
		{
			PointerCaptureController capture;
			REQUIRE(capture.Acquire(owner));
			capture.ModeExited();
			CHECK_FALSE(capture.IsHeld());
			CHECK(capture.LastRelease() == CaptureRelease::ModeExit);
			CHECK(capture.Forced() == 1);
		}
	}

	/* A forced release may also come through Release, from anyone: the world
	 * changing is not the owner's to refuse. */
	PointerCaptureController capture;
	REQUIRE(capture.Acquire(CaptureOwner::Camera));
	REQUIRE(capture.Release(CaptureOwner::Gui, CaptureRelease::FocusLost));
	CHECK_FALSE(capture.IsHeld());

	/* Forcing when nothing is held is not an error: the state asked for is the
	 * state already there. */
	capture.Escape();
	CHECK_FALSE(capture.IsHeld());
	CHECK(capture.IsConsistent());
}

TEST_CASE("W05-013 a released pointer can be taken by anyone next")
{
	PointerCaptureController capture;
	for (CaptureOwner first : CLAIMANTS) {
		for (CaptureOwner second : CLAIMANTS) {
			REQUIRE(capture.Acquire(first));
			REQUIRE(capture.Release(first, CaptureRelease::Finished));
			REQUIRE(capture.Acquire(second));
			INFO(std::string(CaptureOwnerName(first)) << " then " << std::string(CaptureOwnerName(second)));
			REQUIRE(capture.Owner() == second);
			REQUIRE(capture.Release(second, CaptureRelease::Finished));
		}
	}
	CHECK(capture.IsConsistent());
	CHECK(capture.Acquired() == 18);
	CHECK(capture.Released() == 18);
}

TEST_CASE("W05-013 a hundred-transition fuzz always ends somewhere valid")
{
	Lcg random{0xDEADBEEFu};

	for (int sequence = 0; sequence < 1000; ++sequence) {
		PointerCaptureController capture;
		for (int step = 0; step < 100; ++step) {
			switch (random.Next(5)) {
				case 0:
				case 1:
					(void)capture.Acquire(CLAIMANTS[random.Next(CLAIMANTS.size())]);
					break;
				case 2:
				case 3:
					(void)capture.Release(CLAIMANTS[random.Next(CLAIMANTS.size())], REASONS[random.Next(REASONS.size())]);
					break;
				default:
					capture.ForceRelease(REASONS[random.Next(REASONS.size())]);
					break;
			}

			/* After every single transition, not only at the end. */
			REQUIRE(capture.IsConsistent());
			const CaptureOwner owner = capture.Owner();
			REQUIRE((owner == CaptureOwner::None || owner == CaptureOwner::Gui || owner == CaptureOwner::Camera || owner == CaptureOwner::WorldTool));
			REQUIRE(capture.IsHeld() == (owner != CaptureOwner::None));
			if (capture.IsHeld()) REQUIRE_FALSE(capture.CanAcquire(CaptureOwner::Gui));
		}

		/* Whatever happened, the mode can always be left cleanly. */
		capture.ModeExited();
		REQUIRE_FALSE(capture.IsHeld());
		REQUIRE(capture.IsConsistent());
	}
}

TEST_CASE("W05-013 the controller says what it has been doing")
{
	PointerCaptureController capture;
	REQUIRE(capture.Acquire(CaptureOwner::WorldTool));
	REQUIRE_FALSE(capture.Acquire(CaptureOwner::Camera));
	capture.Escape();

	const std::string description = capture.Describe();
	CHECK(description.find("none") != std::string::npos);
	CHECK(description.find("1 rejected") != std::string::npos);
	CHECK(description.find("escape") != std::string::npos);
	CHECK(std::string(CaptureReleaseName(CaptureRelease::ModeExit)) == "mode-exit");
}
