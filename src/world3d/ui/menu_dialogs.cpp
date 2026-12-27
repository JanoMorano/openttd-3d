/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "menu_dialogs.h"
#include <iomanip>
#include <locale>
#include <sstream>
namespace World3D::UI {
namespace {
std::string Decimal(float value)
{
	std::ostringstream out; out.imbue(std::locale::classic());
	out << std::setprecision(std::numeric_limits<float>::max_digits10) << value;
	return out.str();
}
std::optional<float> ReadAngle(std::string_view text)
{
	std::istringstream in{std::string(text)}; in.imbue(std::locale::classic());
	float value = 0; in >> std::noskipws >> value;
	if (!in || !in.eof()) return {};
	return value;
}
}
void MenuDialogs::OpenSettings(PresentationSettings current, uint32_t focus)
{
	this->page = DialogPage::Settings; this->return_focus = focus;
	this->settings = SettingsPresenter(current, focus); this->settings_issue = SettingsIssue::None;
	const std::array<float, 3> values{current.initial_yaw, current.initial_pitch, current.initial_fov};
	for (size_t i = 0; i < values.size(); ++i) {
		this->angles[i].text = Decimal(values[i]); this->angles[i].caret = this->angles[i].text.size();
	}
}
void MenuDialogs::OpenGeneration(uint32_t focus)
{
	this->page = DialogPage::Generation; this->return_focus = focus; this->generation_issue = GenerationIssue::None;
	this->seed = {this->form.exact_seed, this->form.exact_seed.size()};
}
MenuDialogs::EditValue *MenuDialogs::Field(DialogControl control)
{
	if (this->page == DialogPage::Settings && control >= DialogControl::Yaw && control <= DialogControl::Fov) return &this->angles[ControlId(control) - ControlId(DialogControl::Yaw)];
	if (this->page == DialogPage::Generation && control == DialogControl::Seed) return &this->seed;
	return nullptr;
}
const MenuDialogs::EditValue *MenuDialogs::Field(DialogControl control) const
{
	if (this->page == DialogPage::Settings && control >= DialogControl::Yaw && control <= DialogControl::Fov) return &this->angles[ControlId(control) - ControlId(DialogControl::Yaw)];
	if (this->page == DialogPage::Generation && control == DialogControl::Seed) return &this->seed;
	return nullptr;
}
std::string_view MenuDialogs::Text(DialogControl control) const
{
	const auto *field = this->Field(control); return field ? std::string_view(field->text) : std::string_view{};
}
size_t MenuDialogs::Caret(DialogControl control) const
{
	const auto *field = this->Field(control); return field ? field->caret : 0;
}
void MenuDialogs::Edit(EditValue &field, const UiAction &action)
{
	const auto previous = [&] {
		size_t pos = field.caret; if (pos > 0) --pos;
		while (pos > 0 && (uint8_t(field.text[pos]) & 0xC0) == 0x80) --pos;
		return pos;
	};
	const auto next = [&] {
		size_t pos = field.caret; if (pos < field.text.size()) ++pos;
		while (pos < field.text.size() && (uint8_t(field.text[pos]) & 0xC0) == 0x80) ++pos;
		return pos;
	};
	if (action.kind == UiActionKind::Text) {
		if (field.text.size() + action.text.size() <= 64) { field.text.insert(field.caret, action.text); field.caret += action.text.size(); }
		return;
	}
	switch (action.key) {
		case UiKey::Left: field.caret = previous(); break;
		case UiKey::Right: field.caret = next(); break;
		case UiKey::Home: field.caret = 0; break;
		case UiKey::End: field.caret = field.text.size(); break;
		case UiKey::Delete: field.text.erase(field.caret, next() - field.caret); break;
		case UiKey::Backspace: {
			const auto pos = previous(); field.text.erase(pos, field.caret - pos); field.caret = pos; break;
		}
		default: break;
	}
}
std::optional<DialogOutcome> MenuDialogs::ApplySettings()
{
	auto candidate = this->settings.Draft();
	const std::array<float PresentationSettings::*, 3> fields{&PresentationSettings::initial_yaw, &PresentationSettings::initial_pitch, &PresentationSettings::initial_fov};
	const std::array<SettingsIssue, 3> issues{SettingsIssue::Yaw, SettingsIssue::Pitch, SettingsIssue::Fov};
	for (size_t i = 0; i < fields.size(); ++i) {
		const auto angle = ReadAngle(this->angles[i].text);
		if (!angle) { this->settings_issue = issues[i]; return {}; }
		candidate.*fields[i] = *angle;
	}
	this->settings.Draft() = candidate; const auto applied = this->settings.Apply();
	this->settings_issue = this->settings.Issue(); if (!applied) return {};
	this->page = DialogPage::None;
	return DialogOutcome{applied.Value().return_focus, applied.Value().settings, {}};
}
std::optional<DialogOutcome> MenuDialogs::SubmitGeneration()
{
	this->generation_issue = this->form.Issue(); const auto request = this->form.Validate(); if (!request) return {};
	return DialogOutcome{this->return_focus, {}, request.Value()};
}
std::optional<DialogOutcome> MenuDialogs::Handle(const UiAction &action)
{
	if (this->page == DialogPage::None) return {};
	const auto control = static_cast<DialogControl>(action.target);
	const bool cancel = action.kind == UiActionKind::Cancel || (action.kind == UiActionKind::Activate &&
		((this->page == DialogPage::Settings && control == DialogControl::Cancel) || (this->page == DialogPage::Generation && control == DialogControl::Back)));
	if (cancel) {
		if (this->page == DialogPage::Settings) this->settings.Draft() = this->settings.Cancel().settings;
		this->page = DialogPage::None; return DialogOutcome{this->return_focus, {}, {}};
	}
	if (auto *field = this->Field(control); field && (action.kind == UiActionKind::Text || action.kind == UiActionKind::Edit)) {
		if (action.kind == UiActionKind::Edit && action.key == UiKey::Enter) return this->page == DialogPage::Settings ? this->ApplySettings() : this->SubmitGeneration();
		Edit(*field, action); this->settings_issue = SettingsIssue::None; this->generation_issue = GenerationIssue::None;
		if (this->page == DialogPage::Generation) this->form.exact_seed = this->seed.text;
		return {};
	}
	if (action.kind != UiActionKind::Activate) return {};
	if (this->page == DialogPage::Settings) {
		switch (control) {
			case DialogControl::Scale: this->settings.Draft().ui_scale = this->settings.Draft().ui_scale == 1 ? 2 : 1; break;
			case DialogControl::Motion: this->settings.Draft().reduced_motion = !this->settings.Draft().reduced_motion; break;
			case DialogControl::Apply: return this->ApplySettings();
			default: return {};
		}
		this->settings_issue = SettingsIssue::None;
	} else {
		switch (control) {
			case DialogControl::Climate: this->form.landscape = (this->form.landscape + 1) % 4; break;
			case DialogControl::Width: this->form.width = this->form.width == 64 ? 128 : 64; break;
			case DialogControl::Height: this->form.height = this->form.height == 64 ? 128 : 64; break;
			case DialogControl::SeedMode: this->form.seed_mode = this->form.seed_mode == Frontend::SeedMode::Automatic ? Frontend::SeedMode::Exact : Frontend::SeedMode::Automatic; break;
			case DialogControl::Road: this->form.include_road_example = !this->form.include_road_example; break;
			case DialogControl::Start: return this->SubmitGeneration();
			default: return {};
		}
		this->generation_issue = GenerationIssue::None;
	}
	return {};
}
}
