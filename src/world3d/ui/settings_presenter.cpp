/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "settings_presenter.h"
#include "../math/camera_state.h"
#include "../../table/strings.h"
namespace World3D::UI {
SettingsIssue SettingsPresenter::Issue() const
{
	const auto &settings = this->draft;
	if (settings.ui_scale != 1 && settings.ui_scale != 2) return SettingsIssue::UiScale;
	if (!std::isfinite(settings.initial_yaw) || settings.initial_yaw < 0 || settings.initial_yaw >= 360) return SettingsIssue::Yaw;
	if (!std::isfinite(settings.initial_pitch) || settings.initial_pitch < CAMERA_MIN_PITCH || settings.initial_pitch > CAMERA_MAX_PITCH) return SettingsIssue::Pitch;
	if (!std::isfinite(settings.initial_fov) || settings.initial_fov < CAMERA_MIN_FOV || settings.initial_fov > CAMERA_MAX_FOV) return SettingsIssue::Fov;
	return SettingsIssue::None;
}
Backend::Result<SettingsOutcome> SettingsPresenter::Apply() const
{
	if (this->Issue() != SettingsIssue::None) return Backend::Error(Backend::ErrorCategory::InvalidData, "Invalid M1 presentation settings");
	return SettingsOutcome{this->draft, this->return_focus};
}
SettingsOutcome SettingsPresenter::Cancel() const { return {this->opening, this->return_focus}; }
StringID SettingsPresenter::Label(SettingsLabel label)
{
	switch (label) {
		case SettingsLabel::Title: return STR_V2_M1_SETTINGS;
		case SettingsLabel::Scale: return STR_V2_M1_UI_SCALE;
		case SettingsLabel::ScaleOne: return STR_V2_M1_SCALE_ONE;
		case SettingsLabel::ScaleTwo: return STR_V2_M1_SCALE_TWO;
		case SettingsLabel::ReducedMotion: return STR_V2_M1_REDUCED_MOTION;
		case SettingsLabel::Yaw: return STR_V2_M1_INITIAL_YAW;
		case SettingsLabel::Pitch: return STR_V2_M1_INITIAL_PITCH;
		case SettingsLabel::Fov: return STR_V2_M1_INITIAL_FOV;
		case SettingsLabel::Apply: return STR_V2_M1_APPLY;
		case SettingsLabel::Cancel: return STR_V2_M1_CANCEL;
	}
	return INVALID_STRING_ID;
}
StringID SettingsPresenter::ErrorLabel(SettingsIssue issue)
{
	switch (issue) {
		case SettingsIssue::None: return INVALID_STRING_ID;
		case SettingsIssue::UiScale: return STR_V2_M1_SCALE_ERROR;
		case SettingsIssue::Yaw: return STR_V2_M1_YAW_ERROR;
		case SettingsIssue::Pitch: return STR_V2_M1_PITCH_ERROR;
		case SettingsIssue::Fov: return STR_V2_M1_FOV_ERROR;
	}
	return INVALID_STRING_ID;
}
std::vector<StringID> SettingsPresenter::RequiredTextIds()
{
	return {Label(SettingsLabel::Title), Label(SettingsLabel::Scale), Label(SettingsLabel::ScaleOne), Label(SettingsLabel::ScaleTwo),
		Label(SettingsLabel::ReducedMotion), Label(SettingsLabel::Yaw), Label(SettingsLabel::Pitch), Label(SettingsLabel::Fov),
		Label(SettingsLabel::Apply), Label(SettingsLabel::Cancel), ErrorLabel(SettingsIssue::UiScale), ErrorLabel(SettingsIssue::Yaw),
		ErrorLabel(SettingsIssue::Pitch), ErrorLabel(SettingsIssue::Fov)};
}
}
