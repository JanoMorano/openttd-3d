/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_UI_MENU_DIALOGS_H
#define WORLD3D_UI_MENU_DIALOGS_H
#include "generation_form.h"
#include "settings_presenter.h"
#include "input.h"
#include <array>
namespace World3D::UI {
enum class DialogPage { None, Settings, Generation };
enum class DialogControl : uint32_t {
	Settings = 400, Scale, Motion, Yaw, Pitch, Fov, Apply, Cancel,
	Generation = 500, Climate, Width, Height, SeedMode, Seed, Road, Start, Back,
};
constexpr uint32_t ControlId(DialogControl control) { return uint32_t(control); }
struct DialogOutcome {
	uint32_t return_focus = 0;
	std::optional<PresentationSettings> settings;
	std::optional<Frontend::GenerationRequest> generation;
};
/** Owned modal views and closing intents; the native owner alone dispatches session actions. */
class MenuDialogs {
public:
	void OpenSettings(PresentationSettings, uint32_t return_focus);
	void OpenGeneration(uint32_t return_focus);
	std::optional<DialogOutcome> Handle(const UiAction &);
	DialogPage Page() const { return this->page; }
	const PresentationSettings &SettingsValues() const { return this->settings.Draft(); }
	const GenerationForm &GenerationValues() const { return this->form; }
	SettingsIssue SettingsProblem() const { return this->settings_issue; }
	GenerationIssue GenerationProblem() const { return this->generation_issue; }
	std::string_view Text(DialogControl) const;
	size_t Caret(DialogControl) const;
private:
	struct EditValue { std::string text; size_t caret = 0; };
	EditValue *Field(DialogControl);
	const EditValue *Field(DialogControl) const;
	static void Edit(EditValue &, const UiAction &);
	std::optional<DialogOutcome> ApplySettings();
	std::optional<DialogOutcome> SubmitGeneration();
	DialogPage page = DialogPage::None;
	uint32_t return_focus = 0;
	SettingsPresenter settings{{}, 0};
	GenerationForm form;
	std::array<EditValue, 3> angles;
	EditValue seed{"0", 1};
	SettingsIssue settings_issue = SettingsIssue::None;
	GenerationIssue generation_issue = GenerationIssue::None;
};
}
#endif
