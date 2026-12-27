/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_UI_SETTINGS_PRESENTER_H
#define WORLD3D_UI_SETTINGS_PRESENTER_H
#include "../backend/result.h"
#include "../../strings_type.h"
#include <cstdint>
#include <vector>
namespace World3D::UI {
struct PresentationSettings {
	uint8_t ui_scale = 1;
	bool reduced_motion = false;
	float initial_yaw = 225;
	float initial_pitch = 55;
	float initial_fov = 45;
};
enum class SettingsIssue { None, UiScale, Yaw, Pitch, Fov };
enum class SettingsLabel { Title, Scale, ScaleOne, ScaleTwo, ReducedMotion, Yaw, Pitch, Fov, Apply, Cancel };
struct SettingsOutcome { PresentationSettings settings; uint32_t return_focus = 0; };
/** Owned modal draft. No original settings/window/simulation reference. */
class SettingsPresenter {
public:
	SettingsPresenter(PresentationSettings current, uint32_t return_focus) : opening(current), draft(current), return_focus(return_focus) {}
	PresentationSettings &Draft() { return this->draft; }
	const PresentationSettings &Draft() const { return this->draft; }
	SettingsIssue Issue() const;
	Backend::Result<SettingsOutcome> Apply() const;
	SettingsOutcome Cancel() const;
	static StringID Label(SettingsLabel);
	static StringID ErrorLabel(SettingsIssue);
	static std::vector<StringID> RequiredTextIds();
private:
	PresentationSettings opening, draft;
	uint32_t return_focus;
};
}
#endif
