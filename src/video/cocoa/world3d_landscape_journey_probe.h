/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_JOURNEY_PROBE_H
#define WORLD3D_LANDSCAPE_JOURNEY_PROBE_H
#include "../../world3d/math/camera_bookmarks.h"
#include <array>

/** Frozen landscape-vs1.contract.json route; never extrapolate or advance simulation. */
inline std::optional<World3D::CameraBookmark> World3DLandscapeJourneyCamera(double seconds)
{
	if(!std::isfinite(seconds) || seconds<0 || seconds>600)return {};
	struct Point {double t;float x,z,yaw;};
	constexpr std::array<Point,5> points{{{0,256,256,45},{120,16,256,135},{240,16,16,225},{420,496,496,315},{600,256,256,405}}};
	for(size_t i=1;i<points.size();++i)if(seconds<=points[i].t) {
		const auto &a=points[i-1],&b=points[i];const float f=float((seconds-a.t)/(b.t-a.t));
		return World3D::CameraBookmark{{a.x+(b.x-a.x)*f,0,a.z+(b.z-a.z)*f},std::fmod(a.yaw+(b.yaw-a.yaw)*f,360.0f),55,32};
	}
	return {};
}

class VideoDriver_Cocoa;
/** Count real elapsed time only between consecutive focused observations. */
class World3DLandscapeJourneyClock {
public:
	bool Observe(double now, bool focused)
	{
		if(!std::isfinite(now) || now<0 || (last && now<*last))return false;
		if(last && active && focused)elapsed+=now-*last;
		last=now;active=focused;return true;
	}
	double Elapsed() const {return elapsed;}
	bool Active() const {return active;}
private:
	std::optional<double> last;
	double elapsed=0;
	bool active=false;
};

inline bool World3DLandscapeJourneyPoseMatches(const World3D::CameraBookmark &actual,double seconds,float tolerance=1)
{
	const auto expected=World3DLandscapeJourneyCamera(seconds);
	if(!expected || !World3D::IsFinite(actual.target) || !std::isfinite(actual.yaw) || !std::isfinite(actual.pitch) || !std::isfinite(actual.distance))return false;
	return std::hypot(actual.target.x-expected->target.x,actual.target.z-expected->target.z)<=tolerance &&
		std::abs(std::remainder(actual.yaw-expected->yaw,360.0f))<=tolerance &&
		std::abs(actual.pitch-55)<=.05f && std::abs(actual.distance-32)<=.05f;
}

/** Native style bits may change before AppKit has finished the transition. */
inline bool World3DLandscapeJourneyFullscreenReady(bool expected, bool style_fullscreen, bool transition_complete)
{
	return transition_complete && expected == style_fullscreen;
}

/** Explicit journey-v1 observer/controller of the existing native window only. */
void TickWorld3DLandscapeJourney(VideoDriver_Cocoa *driver);
void BeginWorld3DLandscapeJourneyFrame(VideoDriver_Cocoa *driver);
void PresentWorld3DLandscapeJourneyFrame(VideoDriver_Cocoa *driver);
void ClassicWorld3DLandscapeJourneyFrame();
void FinishWorld3DLandscapeJourney(VideoDriver_Cocoa *driver);
#endif
